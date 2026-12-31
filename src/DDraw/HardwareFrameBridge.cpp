#include "config.h"
#if HARDWARE_RENDERER_ENABLE
// Developer-only diagnostic log (writes tdraw-models.log and honours
// tdraw-models.capture). Defaults to 0 so shipped builds create no extra files.
#ifndef TDRAW_MODEL_DIAGNOSTIC_LOG
#define TDRAW_MODEL_DIAGNOSTIC_LOG 0
#endif
#define NOMINMAX
#include "HardwareFrameBridge.h"
#include "DisplayBackend/OwnedDisplayApi.h"
#include "DisplayBackend/OwnedBackend.h"
#include "DisplayBackend/OwnedSettings.h"
#include "ModelOptions.h"
#include "NativeStockDraws.h"
#include "NativeSolidPolygon.h"
#include "NativeOverlaySurface.h"
#include "NativeDrawGate.h"
#include "ModelCapture.h"
#include "PostSimulationScene.h"
#ifndef TADR_MODEL_TEST
#include "tamem.h"
#include "tafunctions.h"
#else
#include "../../tools/model-test-host.h"
#include "OrderedBattleEffects.h"
#endif
#include <GL/gl.h>
#include "ModelGlCore.h"
#include <intrin.h>
#include <emmintrin.h>
#include <algorithm>
#include <cstdio>
#include <cstdarg>
#include <cstring>
#include <memory>
#include <utility>
#include <cmath>
#include <cstdint>
#include <map>
#include <list>
#include <unordered_set>
#include <unordered_map>
#include <set>
#include <tuple>
#include <type_traits>
#include <string>
#if HARDWARE_RENDERER_ENABLE
#include <deque>
#include "Vulkan/LiveDevice.h"
#include "DisplayBackend/NativeVulkan.h"
#endif

#pragma comment(lib,"opengl32.lib")
#pragma comment(lib,"gdi32.lib")
#pragma comment(lib,"user32.lib")

namespace HardwareFrameBridge
{
    inline uint64_t NextSpriteSerial()
    {
        static volatile LONG64 next = 0;
        return static_cast<uint64_t>(InterlockedIncrement64(&next));
    }
    struct Sprite
    {
        unsigned width=0,height=0;BYTE key=1;unsigned long long hash=0;
        uint64_t cacheSerial=0; // non-zero only for immutable cached sprites (0 for per-frame solid polygons)
        mutable std::vector<BYTE> pixels;
        std::unique_ptr<NativeSolidPolygon::Command> polygon;
        RECT visible={}; // Non-key extent plus one texel for bilinear coverage.
        RECT lightVisible={}; // Index79 adds no RGB; world destination alpha is1.
        bool lightCompatible=false; // immutable classification; current source bytes still validated
    };
}

namespace
{
    constexpr unsigned MaxWorldLayers=65536;
#ifdef TADR_MODEL_TEST
    bool g_testR33Burst=false;
    bool g_testNoPresentationAPI=false;
    bool g_testR29Mode=false;
    bool g_testR28Mode=false;
    bool g_testR27Mode=false;
    bool g_testR26Mode=false;
    bool g_testR24Mode=false;
    bool g_testR23Mode=false,g_testNoCaptureSIMD=false,g_testSpriteHashCollision=false;
    bool g_testR22Mode=false;
    bool g_testR21Mode=false,g_testR20Submission=false,g_testNoOwnershipMap=false;
    bool g_testByteMasks=false;
#endif
    bool PackedMasks()
    {
#ifdef TADR_MODEL_TEST
        return !g_testByteMasks;
#else
        return true;
#endif
    }
    bool PackedWorldCoverage()
    {
#ifdef TADR_MODEL_TEST
        return !g_testR29Mode;
#else
        return true;
#endif
    }
    bool TightSpriteOwnership()
    {
#ifdef TADR_MODEL_TEST
        return !g_testR28Mode && !g_testR27Mode && !g_testR26Mode;
#else
        return true;
#endif
    }
    bool ModernMasks()
    {
#ifdef TADR_MODEL_TEST
        return !g_testR27Mode && !g_testR26Mode;
#else
        return true;
#endif
    }
    bool ModernEffectCapture()
    {
#ifdef TADR_MODEL_TEST
        return !g_testR26Mode;
#else
        return true;
#endif
    }
    using HardwareFrameBridge::Sprite;
    bool PrepareSpritePixels(const Sprite& sprite)
    {
        if (!sprite.polygon) return true;
        auto& command = *sprite.polygon;
        std::call_once(command.ready, [&]()
        {
            command.painted = NativeSolidPolygon::Rasterize(command, sprite.pixels.data(), sprite.width, sprite.height, sprite.key);
        });
        return command.painted;
    }
    NativeSolidPolygon::Kernel g_stockPolygonKernel = nullptr;
    unsigned g_queuedPolygons = 0;
    unsigned g_earlyChecks=0,g_earlyDraws=0,g_poseOnlyDraws=0,g_cleanCacheDraws=0;
    size_t g_queuedPolygonBytes = 0;
#include "GpuCaptureBytes.inl"
    struct SpriteAsset {std::shared_ptr<const Sprite> sprite;unsigned seen=0;};
    std::list<SpriteAsset> g_spriteAssets;
    std::multimap<unsigned long long,std::list<SpriteAsset>::iterator> g_spriteIndex;
    std::vector<BYTE> g_spriteDecode;
    size_t g_spriteAssetBytes=0;unsigned g_spriteClock=0;
    struct SpriteSource {unsigned width=0,height=0;BYTE key=0;bool compressed=false,cpuExact=false;std::vector<BYTE> encoding;std::weak_ptr<const Sprite> sprite;unsigned long long seen=0;std::list<const BYTE*>::iterator age;};
    std::unordered_map<const BYTE*,SpriteSource> g_spriteSources;size_t g_spriteSourceBytes=0;unsigned long long g_sourceClock=0;std::list<const BYTE*> g_sourceAge;
    unsigned g_sourceHits=0,g_spriteDecodes=0;bool g_sourceDisabled=false;
#ifdef TADR_MODEL_TEST
    bool g_testNoSpriteSourceCache=false;
#endif
    bool SourceMatches(const BYTE* input,const SpriteSource& entry,const Sprite& sprite)
    {
        // Only this draw's current argument is followed. Never follow a saved
        // engine pointer; source-address reuse must compare all current bytes.
        __try
        {
            if(!input)return false;
            if(!entry.compressed)return memcmp(input,sprite.pixels.data(),sprite.pixels.size())==0;
            if(FastCaptureBytes())return memcmp(input,entry.encoding.data(),entry.encoding.size())==0;
            const BYTE* saved=entry.encoding.data();const BYTE* limit=saved+entry.encoding.size();
            for(unsigned row=0;row<entry.height;++row)
            {
                if(saved+2>limit)return false;WORD length=*reinterpret_cast<const WORD*>(saved);
                if(*reinterpret_cast<const WORD*>(input)!=length || saved+2+length>limit || memcmp(input,saved,2+length))return false;
                saved+=2+length;input+=2+length;
            }
            return saved==limit;
        }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
    }
    bool CopyEncoding(const BYTE* input,BYTE* output,size_t size)
    {__try{if(!input)return false;memcpy(output,input,size);return true;}__except(EXCEPTION_EXECUTE_HANDLER){return false;}}
#ifdef TADR_MODEL_TEST
    constexpr size_t SpriteSourceCacheBudget=16*1024*1024;
    constexpr size_t SpriteAssetCacheBudget=16*1024*1024;
    constexpr size_t LayerPoolBudget=8*1024*1024;
#else
    constexpr size_t SpriteSourceCacheBudget=12*1024*1024;
    constexpr size_t SpriteAssetCacheBudget=12*1024*1024;
    constexpr size_t LayerPoolBudget=4*1024*1024;
#endif
    void RememberSource(const BYTE* input,unsigned width,unsigned height,BYTE key,bool compressed,size_t encodedBytes,const std::shared_ptr<const Sprite>& sprite,bool cpuExact)
    {
        if(g_sourceDisabled || encodedBytes>SpriteSourceCacheBudget)return;
#ifdef TADR_MODEL_TEST
        if(g_testNoSpriteSourceCache)return;
#endif
        try
        {
            SpriteSource entry;entry.width=width;entry.height=height;entry.key=key;entry.compressed=compressed;entry.cpuExact=cpuExact;entry.sprite=sprite;entry.seen=++g_sourceClock;
            if(compressed){entry.encoding.resize(encodedBytes);if(!CopyEncoding(input,entry.encoding.data(),encodedBytes))return;}
            auto old=g_spriteSources.find(input);if(old!=g_spriteSources.end()){g_spriteSourceBytes-=old->second.encoding.size();g_sourceAge.erase(old->second.age);g_spriteSources.erase(old);}
            while(!g_spriteSources.empty() && (g_spriteSources.size()>=4096 || g_spriteSourceBytes+entry.encoding.size()>SpriteSourceCacheBudget))
            {
                auto oldest=FastCaptureBytes()?g_spriteSources.find(g_sourceAge.back()):std::min_element(g_spriteSources.begin(),g_spriteSources.end(),[](const auto& a,const auto& b){return a.second.seen<b.second.seen;});
                g_spriteSourceBytes-=oldest->second.encoding.size();g_sourceAge.erase(oldest->second.age);g_spriteSources.erase(oldest);
            }
            auto added=g_spriteSources.emplace(input,std::move(entry)).first;
            try{g_sourceAge.push_front(input);}catch(...){g_spriteSources.erase(added);throw;}added->second.age=g_sourceAge.begin();g_spriteSourceBytes+=added->second.encoding.size();
        }
        catch(...){g_sourceDisabled=true;g_spriteSources.clear();g_sourceAge.clear();g_spriteSourceBytes=0;}
    }

    bool DecodeSprite(const BYTE* input,unsigned width,unsigned height,BYTE key,bool compressed,BYTE* output,size_t* encodedBytes=nullptr,bool* cpuExact=nullptr)
    {
        __try
        {
            if(!input || !output)return false;if(cpuExact)*cpuExact=true;
            if(!compressed){size_t area=static_cast<size_t>(width)*height;memcpy(output,input,area);if(encodedBytes)*encodedBytes=area;return true;}
            const BYTE* start=input;
            memset(output,key,static_cast<size_t>(width)*height);
            for(unsigned row=0;row<height;++row)
            {
                unsigned length=*reinterpret_cast<const WORD*>(input);input+=2;
                if(length>width*3+2)return false;const BYTE* end=input+length;unsigned x=0;
                while(input<end && x<width)
                {
                    BYTE code=*input++;unsigned count=(code&1)?code>>1:(code>>2)+1;
                    if(count>width-x)return false;
                    if(!(code&1))
                    {
                        unsigned bytes=(code&2)?1:count;if(static_cast<size_t>(end-input)<bytes)return false;
                        if(cpuExact && ((code&2)?*input==key:memchr(input,key,count)!=nullptr))*cpuExact=false;
                        if(code&2)memset(output+static_cast<size_t>(row)*width+x,*input++,count);
                        else {memcpy(output+static_cast<size_t>(row)*width+x,input,count);input+=count;}
                    }
                    x+=count;
                }
                if(input!=end)return false;
                if(cpuExact && length && x!=width)*cpuExact=false;
            }
            if(encodedBytes)*encodedBytes=static_cast<size_t>(input-start);return true;
        }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
    }
    std::shared_ptr<const Sprite> OwnSprite(unsigned width,unsigned height,BYTE key,const BYTE* pixels,bool compressed,bool requireExact=false)
    {
        bool probe=!g_sourceDisabled;
#ifdef TADR_MODEL_TEST
        probe=probe && !g_testNoSpriteSourceCache;
#endif
        if(probe)
        {
            auto found=g_spriteSources.find(pixels);
            if(found!=g_spriteSources.end())
            {
                auto& source=found->second;auto owned=source.sprite.lock();
                if(owned && source.width==width && source.height==height && source.key==key && source.compressed==compressed && SourceMatches(pixels,source,*owned))
                {
                    if(requireExact && !source.cpuExact)return nullptr;
                    source.seen=++g_sourceClock;g_sourceAge.splice(g_sourceAge.begin(),g_sourceAge,source.age);++g_sourceHits;return owned;
                }
            }
        }
        size_t area=static_cast<size_t>(width)*height;g_spriteDecode.resize(area);size_t encodedBytes=0;bool cpuExact=false;++g_spriteDecodes;
        if(!DecodeSprite(pixels,width,height,key,compressed,g_spriteDecode.data(),&encodedBytes,&cpuExact) ||
            (requireExact && !cpuExact))return nullptr;
        unsigned long long hash=SpriteContentHash(g_spriteDecode);
        auto range=g_spriteIndex.equal_range(hash);
        for(auto entry=range.first;entry!=range.second;++entry)
        {auto asset=entry->second;if(asset->sprite->width==width && asset->sprite->height==height && asset->sprite->key==key && asset->sprite->pixels==g_spriteDecode)
        {asset->seen=++g_spriteClock;g_spriteAssets.splice(g_spriteAssets.end(),g_spriteAssets,asset);RememberSource(pixels,width,height,key,compressed,encodedBytes,asset->sprite,cpuExact);return asset->sprite;}}
        while(!g_spriteAssets.empty() && (g_spriteAssets.size()>=4096 || g_spriteAssetBytes+area>SpriteAssetCacheBudget))
        {
            auto old=g_spriteAssets.begin();auto entries=g_spriteIndex.equal_range(old->sprite->hash);
            for(auto it=entries.first;it!=entries.second;++it)if(it->second==old){g_spriteIndex.erase(it);break;}
            g_spriteAssetBytes-=old->sprite->pixels.size();g_spriteAssets.erase(old);
        }
        auto owned=std::make_shared<Sprite>();owned->width=width;owned->height=height;owned->key=key;owned->hash=hash;owned->cacheSerial=HardwareFrameBridge::NextSpriteSerial();owned->pixels=g_spriteDecode;
        SpriteExtents(*owned);owned->lightCompatible=std::all_of(owned->pixels.begin(),owned->pixels.end(),[&](BYTE value){return value==key || (value>=79 && value<=110);});
        g_spriteAssetBytes+=area;g_spriteAssets.push_back({owned,++g_spriteClock});auto added=g_spriteAssets.end();--added;g_spriteIndex.emplace(hash,added);RememberSource(pixels,width,height,key,compressed,encodedBytes,owned,cpuExact);return owned;
    }
#include "CpuWorldSprites.inl"
#include "ModelOwnershipMask.inl"
    size_t NativeMaskCharge(unsigned width,unsigned height)
    {
        // Reserve the largest native mask representation, including row padding.
        // Native layers have no CPU colour/background plane until rare recovery,
        // whose actual colour/mask allocation keeps its separate128MiB guard.
        return PackedMasks() && ModernEffectCapture()?static_cast<size_t>((width+63)/64)*8*height:static_cast<size_t>(width)*height*2;
    }
    struct RecoveryOp {unsigned layer=0,overlay=0;RECT bounds={};bool copied=false;};
    struct NanoPoint {int x=0,y=0;BYTE bits=0,color=0;};
    struct StockNanoProfile {unsigned dots=0,tiles=0,spans=0,flushes=0;double flushMs=0;};
    struct Layer
    {
        const void* identity=nullptr;
        unsigned long long serial=0;
        RECT rect={};
        std::shared_ptr<const HardwareFrameBridge::Unit> unit;
        std::shared_ptr<const Sprite> sprite;
        bool draw=true,counted=true,cpuSkipped=false,preview=false,effect=false;int nano=-1,spriteMode=0,lineColor=-1;std::vector<NanoPoint> nanoPoints;
        int lineX0=0,lineY0=0,lineX1=0,lineY1=0;
        DWORD lineRgba=0;bool hasLineRgba=false,displayOnly=false;
        std::shared_ptr<const VisualMotion::Track> lineMotion;
        std::shared_ptr<const VisualMotion::Track> lineTailMotion;
        std::shared_ptr<const VisualMotion::Track> spriteMotion;
        bool lineInterp=false,spriteShadow=false,lineBoltLerp=false;
        float lineU0=0.f,lineU1=0.f;
        std::array<float,4> lineFractions={};
        int gpuPolyColor=-1;
        bool gpuTexturedQuad=false;
        bool gpuGrayRect=false,gpuGraySprite=false;
        BYTE fogDither=0;
        std::shared_ptr<const std::array<BYTE,256>> grayTable;
        std::array<float,8> gpuQuadXY={};
        std::array<int16_t,8> gpuQuadUV={};
        std::vector<BYTE> background;OwnershipMask mask;
        mutable std::vector<BYTE> softwarePixels,softwareMask,softwareTiles;
        mutable unsigned recoveryTiles=0;
        mutable std::shared_ptr<GpuModels::RecoveryGeometry> recoveryGeometry;
    };
    inline DWORD LineColorRgba(const Layer& layer)
    {
        return layer.hasLineRgba?layer.lineRgba:layer.unit->palette[layer.lineColor];
    }
    bool RemainingOwnership(const Layer& layer,const RECT& visible)
    {
        if(!layer.unit || layer.mask.size()!=static_cast<size_t>(layer.unit->width)*layer.unit->height)return false;
        RECT local=visible;OffsetRect(&local,-layer.rect.left,-layer.rect.top);return layer.mask.Any(local,layer.unit->width);
    }
    RECT LayerCoverageBounds(const Layer& layer)
    {
        RECT result=layer.rect;
        if(TightSpriteOwnership() && layer.mask.Compact())
        {result=layer.mask.Bounds();OffsetRect(&result,layer.rect.left,layer.rect.top);}
        return result;
    }
    void TrimSpriteOwnership(Layer& layer)
    {
        if(TightSpriteOwnership() && layer.sprite && layer.unit)
            layer.mask.Clip(layer.sprite->visible,layer.unit->width);
    }
    size_t g_recoveryGeometryRemaining=16*1024*1024;
    GpuModels::RecoveryGeometry* GeometryForRecovery(const Layer& layer)
    {
#ifdef TADR_MODEL_TEST
        if(g_testR21Mode || g_testR20Submission)return nullptr;
#endif
        if(!layer.recoveryGeometry && g_recoveryGeometryRemaining)layer.recoveryGeometry=GpuModels::CreateRecoveryGeometry(reinterpret_cast<uintptr_t>(layer.identity),&g_recoveryGeometryRemaining);return layer.recoveryGeometry.get();
    }
    struct WorldStatistics {size_t eligible=0,total=0;unsigned draws=0,skipped=0;};
    struct WorldFrame : Layer
    {
        unsigned width=0,height=0,frame=0,subjects=0;
        LONG displayEpoch=0;int64_t visualClock=0,visualFrequency=0;
#if HARDWARE_RENDERER_ENABLE
        LONG nativeSceneEpoch=0;
#endif
        bool backgroundPrepared=false,statisticsReady=false;
        WorldStatistics statistics;
        unsigned compactMasks=0;size_t logicalMaskBytes=0,denseMaskBytes=0,coverageBytes=0;
        unsigned independentLights=0,stockWorldSprites=0,stockWorldLights=0;uint64_t independentLightPixels=0,stockWorldPixels=0,stockLightPixels=0;
        CpuSpriteProfile cpuSprites;unsigned nanoDots=0,nanoTiles=0;GpuModels::RecoveryCacheProfile recoveryCache;StockNanoProfile stockNano;
        unsigned queuedPolygons=0;
        unsigned earlyChecks=0,earlyDraws=0,poseOnlyDraws=0,cleanCacheDraws=0;
        unsigned battleSprites=0,battleModels=0,battleFlashes=0,battleFullPasses=0,battleFlashPasses=0;
        unsigned particleSprites=0,particleBatches=0;
        double backSurfaceLockMs=0,snapshotSurfaceLockMs=0,displayMutexMs=0,priorSurfacePresentMs=0;unsigned priorSurfacePresentFrame=0;
        double nativePrepareMs=0,finalSnapshotMs=0;unsigned long long composeThreadCycles=0;
        double composeMs=0,recoveryMs=0,overlayRecoveryMs=0,unitSnapshotMs=0,effectSnapshotMs=0,spriteSnapshotMs=0;unsigned effectRasterizations=0,effectTileHits=0,sourceHits=0,spriteDecodes=0;unsigned recoveryCalls=0,recoveryCaches=0,layerLimitRejects=0,emptyOverlapRejects=0,preparedGeometryKiB=0;unsigned long long recoveryPixels=0;
        std::vector<BYTE> indices;
        std::vector<Layer> layers;
        std::vector<RecoveryOp> recoveryOps;
        ModelCapture::CaptureProfile modelCaptureCosts;
        DWORD basePalette[256]={};
        bool hasBasePalette=false;
        LONG clearHardwareCursorGen=0;
    };
#if HARDWARE_RENDERER_ENABLE && !defined(TADR_MODEL_TEST)
    volatile LONG g_hwCursorObserveFlip=0;
    volatile LONG g_hwCursorClearStockStamp=0;
    volatile LONG g_hwCursorClearStockGen=0;
    bool g_dialogCursorActive=false,g_hwCursorPendingClearLocal=false;
    LONG g_hwCursorPendingClearGen=0;
    DWORD g_dialogCursorHoldUntil=0,g_hwCursorBackoffUntil=0;
#endif
    DWORD g_lastFramePalette[256]={};
    bool g_lastFramePaletteValid=false;
    const DWORD* FramePalette(const WorldFrame& frame)
    {
        if(frame.unit && !frame.hasLineRgba)return frame.unit->palette;
        return frame.hasBasePalette?frame.basePalette:(frame.unit?frame.unit->palette:g_lastFramePalette);
    }
#include "ModelAirOrder.inl"
    WorldStatistics SummarizeWorld(const WorldFrame& frame)
    {
#ifdef TADR_MODEL_TEST
        if(!g_testR29Mode && frame.statisticsReady)return frame.statistics;
        if(g_testR29Mode && !frame.layers.empty())
        {
            WorldStatistics result;for(const auto& layer:frame.layers){result.eligible+=OwnedCoverageCount(layer.mask);result.total+=layer.mask.size();}
            result.draws=static_cast<unsigned>(std::count_if(frame.layers.begin(),frame.layers.end(),[](const Layer& layer){return layer.draw && layer.counted;}));
            result.skipped=static_cast<unsigned>(std::count_if(frame.layers.begin(),frame.layers.end(),[](const Layer& layer){return layer.draw && layer.cpuSkipped && layer.counted;}));return result;
        }
#else
        if(frame.statisticsReady)return frame.statistics;
#endif
        WorldStatistics result;
        if(frame.layers.empty()){result.eligible=OwnedCoverageCount(frame.mask);result.total=frame.mask.size();result.draws=1;result.skipped=frame.cpuSkipped?1:0;}
        else for(const auto& layer:frame.layers){result.eligible+=OwnedCoverageCount(layer.mask);result.total+=layer.mask.size();if(layer.draw && layer.counted){++result.draws;if(layer.cpuSkipped)++result.skipped;}}
        return result;
    }
    void CacheWorldStatistics(WorldFrame& frame,size_t eligible)
    {
        WorldStatistics result;result.eligible=eligible;
        if(frame.layers.empty()){result.total=frame.mask.size();result.draws=1;result.skipped=frame.cpuSkipped?1:0;}
        else for(const auto& layer:frame.layers){result.total+=layer.mask.size();if(layer.draw && layer.counted){++result.draws;if(layer.cpuSkipped)++result.skipped;}}
        frame.statistics=result;frame.statisticsReady=true;
    }
#include "ModelFrameArchive.inl"
#ifdef TADR_MODEL_TEST
#include "../../tools/retail-sprite-reference.inl"
#endif
    const GLenum FBO=0x8D40, COLOR=0x8CE0, DEPTH=0x8D00, RBO=0x8D41;
    const GLenum TEX0=0x84C0, VERTEX=0x8B31, FRAGMENT=0x8B30;
    struct Placement
    {
        unsigned width=0,height=0,frame=0,blits=0,later=0,overlaps=0;
        RECT rect={};bool valid=false;
    };
    struct Tracking
    {
        const void* pixels=NULL;int pitch=0;Placement placement;
        const void* display=NULL;unsigned displayWidth=0,displayHeight=0;int displayPitch=0;
        bool active=false,subject=false,copied=false,copyFinished=false;
        unsigned subjects=0,canvasWidth=0,canvasHeight=0;int copyX=0,copyY=0;
    } g_tracking;
    volatile LONG g_displayEpoch=0,g_consumedFrame=0;
    INIT_ONCE g_displayInit=INIT_ONCE_STATIC_INIT;
    CRITICAL_SECTION g_displayMutex;
    __declspec(thread) unsigned g_displayDepth=0;
    BOOL CALLBACK InitDisplayLock(PINIT_ONCE,PVOID,PVOID*){InitializeCriticalSection(&g_displayMutex);return TRUE;}
    unsigned g_commandCounts[NativeStockDraws::KindCount]={},g_commandRejects[NativeStockDraws::KindCount]={};
    volatile LONG g_retainFrame=0;
    LONG g_composingEpoch=0,g_copiedEpoch=0;
    WorldFrame g_candidate;
    std::vector<Layer> g_layers;
    std::vector<Layer> g_particlePool;size_t g_particlePoolBytes=0;
    std::vector<Layer> g_spritePool,g_effectPool;size_t g_spritePoolBytes=0,g_effectPoolBytes=0;
    using SpriteStyleKey=std::tuple<unsigned,unsigned,BYTE,bool,bool,const void*>;
    std::map<SpriteStyleKey,std::vector<std::shared_ptr<const HardwareFrameBridge::Unit>>> g_spriteStyles;
    unsigned g_spriteStyleCount=0;
    std::unordered_map<uint64_t,std::shared_ptr<const HardwareFrameBridge::Unit>> g_lineStyles;
    unsigned g_layerLimitRejects=0;
    bool HasLayerRoom()
    {
        size_t limit=MaxWorldLayers;
#ifdef TADR_MODEL_TEST
        if(g_testR33Burst)limit=16384;
        if(g_testR21Mode)limit=4096;
#endif
        if(g_layers.size()<limit)return true;++g_layerLimitRejects;return false;
    }
#ifdef TADR_MODEL_TEST
    bool g_testLegacySpriteCapture=false;
#endif
    size_t LayerStorage(const Layer& layer)
    {return layer.nanoPoints.capacity()*sizeof(NanoPoint)+layer.background.capacity()+layer.mask.capacity()+layer.softwarePixels.capacity()+layer.softwareMask.capacity()+layer.softwareTiles.capacity();}
    Layer TakeLayer(std::vector<Layer>& pool,size_t& bytes)
    {
        Layer fresh;if(pool.empty())return fresh;Layer& old=pool.back();bytes-=LayerStorage(old);
        fresh.background.swap(old.background);fresh.mask.swap(old.mask);fresh.softwarePixels.swap(old.softwarePixels);fresh.softwareMask.swap(old.softwareMask);fresh.softwareTiles.swap(old.softwareTiles);pool.pop_back();
        // A pool owns allocation capacity, never the prior subject/frame's
        // pixels, coverage or recovery state. Every caller starts empty.
        fresh.background.clear();fresh.mask.clear();fresh.softwarePixels.clear();fresh.softwareMask.clear();fresh.softwareTiles.clear();return fresh;
    }
    void RecycleLayers(std::vector<Layer>& layers)
    {
        if(g_particlePool.empty())g_particlePoolBytes=0;
        for(auto& old:layers)
        {
            old.recoveryGeometry.reset();
            old.grayTable.reset();
            if(old.nano>=0 && g_particlePool.size()<MaxWorldLayers && LayerStorage(old)<=LayerPoolBudget-g_particlePoolBytes){g_particlePoolBytes+=LayerStorage(old);old.unit.reset();g_particlePool.push_back(std::move(old));continue;}
            auto* pool=old.sprite?&g_spritePool:old.effect?&g_effectPool:nullptr;
            size_t* bytes=old.sprite?&g_spritePoolBytes:&g_effectPoolBytes;
            if(pool && pool->size()<MaxWorldLayers && *bytes+LayerStorage(old)<=LayerPoolBudget)
            {old.unit.reset();old.sprite.reset();*bytes+=LayerStorage(old);pool->push_back(std::move(old));}
        }
        layers.clear();
    }
    std::shared_ptr<const HardwareFrameBridge::Unit> g_lightFrameStyle;
    unsigned g_independentLights=0,g_stockWorldSprites=0,g_stockWorldLights=0;uint64_t g_independentLightPixels=0,g_stockWorldPixels=0,g_stockLightPixels=0;
    unsigned g_battleSprites=0,g_battleModels=0,g_battleFlashes=0,g_battleFullPasses=0,g_battleFlashPasses=0;
    unsigned long long g_effectSerial=1ull<<62;
    unsigned g_particleSprites=0,g_particleBatches=0;
    std::shared_ptr<const GpuModels::Instance> OverlaySkeleton()
    {
        static const auto marker=[](){auto mesh=std::make_shared<GpuModels::Mesh>();mesh->skeleton.joints.resize(1);mesh->atlasWidth=mesh->atlasHeight=1;mesh->atlas={0};mesh->vertices.resize(3);auto instance=std::make_shared<GpuModels::Instance>();instance->mesh=mesh;instance->current.pieces.resize(1);instance->smooth=false;return std::shared_ptr<const GpuModels::Instance>(instance);}();return marker;
    }
    std::shared_ptr<const HardwareFrameBridge::Unit> SpriteStyle(const HardwareFrameBridge::Unit& base,unsigned width,unsigned height,BYTE key,bool blended,bool lighting,const std::shared_ptr<const std::vector<BYTE>>& blend)
    {
        SpriteStyleKey style(width,height,key,blended,lighting,blend.get());auto found=g_spriteStyles.find(style);
        if(
#ifdef TADR_MODEL_TEST
            !g_testLegacySpriteCapture &&
#endif
            found!=g_spriteStyles.end())for(const auto& unit:found->second)if(unit.get()==&base || !memcmp(unit->palette,base.palette,sizeof(base.palette)))return unit;
        auto unit=std::make_shared<HardwareFrameBridge::Unit>();unit->width=width;unit->height=height;unit->skinned=OverlaySkeleton();unit->stockSurfaces=false;unit->key=key;unit->opacity=blended?.5f:1.f;unit->blend=blend;memcpy(unit->palette,base.palette,sizeof(unit->palette));
        if(
#ifdef TADR_MODEL_TEST
            !g_testLegacySpriteCapture &&
#endif
            g_spriteStyleCount<4096){g_spriteStyles[style].push_back(unit);++g_spriteStyleCount;}return unit;
    }
    std::shared_ptr<const Sprite> SolidDotSprite(unsigned w,unsigned h,BYTE color)
    {
        static std::shared_ptr<const Sprite> cache[4][256];
        const unsigned slot=(w==2?1u:0u)|(h==2?2u:0u);
        auto& entry=cache[slot][color];
        if(!entry)
        {
            auto s=std::make_shared<Sprite>();
            s->width=w;s->height=h;
            s->key=color==0?1:0;
            s->hash=0xD075000000000000ull|(static_cast<uint64_t>(slot)<<8)|color;
            s->cacheSerial=HardwareFrameBridge::NextSpriteSerial();
            s->pixels.assign(static_cast<size_t>(w)*h,color);
            s->visible={0,0,static_cast<LONG>(w),static_cast<LONG>(h)};
            s->lightCompatible=false;
            entry=std::move(s);
        }
        return entry;
    }
    std::shared_ptr<const HardwareFrameBridge::Unit> LineStyle(unsigned width,unsigned height,unsigned scale,unsigned scaleY)
    {
        const uint64_t key=(static_cast<uint64_t>(width)<<36)|(static_cast<uint64_t>(height)<<16)|(static_cast<uint64_t>(scale&255u)<<8)|static_cast<uint64_t>(scaleY&255u);
        if(width<(1u<<16) && height<(1u<<16))
        {
            auto found=g_lineStyles.find(key);
            if(found!=g_lineStyles.end())return found->second;
        }
        auto unit=std::make_shared<HardwareFrameBridge::Unit>();
        unit->width=width;unit->height=height;unit->rasterScale=scale;unit->rasterScaleY=scaleY;unit->skinned=OverlaySkeleton();
        if(width<(1u<<16) && height<(1u<<16) && g_lineStyles.size()<1024)g_lineStyles.emplace(key,unit);
        return unit;
    }
    bool g_currentCandidate=false;
#ifdef TADR_MODEL_TEST
    bool g_testClippedClear=false;
    bool g_testSingleScratch=false;
    bool g_testSpriteMasks=false;
    bool g_testNoTileCache=false,g_testRasterTravel=false;
    bool g_testRecovery46Copies=true, g_testScalarSpriteRecovery=false;
    bool g_testTileStampFailure=false,g_testFullBaseUpload=false,g_testBaseAllocationFailure=false;
    bool g_testNoEffectAtlas=false,g_testLegacyEffectRecovery=false,g_testNoCoverageMerge=false;
    bool g_testNoSpriteAtlas=false;unsigned g_testAtlasLimit=0,g_testModelPageSide=0;
    int g_testScaleFilter=0;
    unsigned long long g_testRecoveryVisits=0;
#endif
    const void* g_subjectIdentity=nullptr;
    unsigned g_subjectBlits=0;
    RECT g_subjectBounds={};
    std::unordered_set<const void*> g_visibleSubjects;
    std::unordered_set<uintptr_t> g_ownedSubjects;
    std::unordered_set<uintptr_t> g_replacedSubjects;
    bool g_previewDrawing=false;
    const void* g_previewPixels=nullptr;int g_previewPitch=0;
    bool g_nanoDrawing=false;
    struct StockNanoTile {unsigned epoch=0;WORD rows[16]={};};
    struct StockNanoState
    {
        const BYTE* pixels=nullptr;int pitch=0;unsigned width=0,height=0,columns=0,epoch=1,count=0;
        LONG dirtyMinX=0,dirtyMinY=0,dirtyMaxX=0,dirtyMaxY=0;
        StockNanoTile* tiles=nullptr;unsigned* dirty=nullptr;unsigned capacity=0;
        std::vector<StockNanoTile> storage;std::vector<unsigned> order;
        StockNanoProfile profile;bool flushing=false;
    } g_stockNano;
    std::shared_ptr<const std::array<BYTE,256>> g_frameGrayTable;
    void FlushStockNano();
    void FlushStockNanoIfOverlaps(const RECT& bounds);
    void PrepareStockNano(const void* pixels,unsigned width,unsigned height,int pitch);
    std::shared_ptr<const HardwareFrameBridge::Unit> g_nanoUnit,g_nanoBatchUnit;
    // At most 8192/16 tiles per axis. Generation tags end a painter run in O(1)
    // without freeing/reallocating map nodes between stock writes. Engine-only;
    // the immutable packet still owns every point and mask. Fixed 2 MiB bound.
    struct NanoTileIndex
    {
        std::array<unsigned,512*512> indices={},epochs={};unsigned epoch=1;
        void clear(){if(++epoch==0){epochs.fill(0);epoch=1;}}
        unsigned& Slot(unsigned key){if(epochs[key]!=epoch){epochs[key]=epoch;indices[key]=~0u;}return indices[key];}
    } g_nanoTiles;
    unsigned g_nanoPointCount=0,g_nanoAccepted=0,g_nanoBatches=0;
#ifdef TADR_MODEL_TEST
    bool g_testNanoBatch=false;
    bool g_testNanoImmediate=false;
#endif
    bool NanoBatching(){
#ifdef TADR_MODEL_TEST
        return g_testNanoBatch;
#else
        return true;
#endif
    }
    volatile LONG g_backendMode=0;DWORD g_backendProbeStart=0;
    volatile LONG g_backendGood=0,g_forceCPU=0,g_displayOmitted=0,g_replacedCount=0;
#if HARDWARE_RENDERER_ENABLE
    volatile LONG g_nativeCommits=0,g_nativeCommitStamp=0;
    volatile LONG g_nativeVulkanActive=0,g_nativeSceneEpoch=0;
#endif
    bool g_skipSwap=false,g_recovering=false,g_frameOmitted=false;
    // Low bits: CPU omissions / confirmed CPU flip. Higher bits identify the
    // omission generation. A fresh omission cannot lose a race with resumption.
    void MarkOmittedBase()
    {
        if(!g_frameOmitted)
        {
            LONG before,after;do{before=InterlockedCompareExchange(&g_displayOmitted,0,0);after=static_cast<LONG>(((static_cast<unsigned>(before)+4u)&~3u)|1u);}
            while(InterlockedCompareExchange(&g_displayOmitted,after,before)!=before);
        }
        g_frameOmitted=true;
    }
    void ConfirmCPUFlip()
    {
        LONG before;do{before=InterlockedCompareExchange(&g_displayOmitted,0,0);if(!(before&1))return;}
        while(InterlockedCompareExchange(&g_displayOmitted,before|2,before)!=before);
    }
    bool DrainCPUResume()
    {
        LONG before=InterlockedCompareExchange(&g_displayOmitted,0,0);
        return (before&3)==3 && InterlockedCompareExchange(&g_displayOmitted,before&~3,before)==before;
    }
    void(*g_softwareRecovery)()=nullptr;
    void(*g_softwareRegionRecovery)(const void*,const RECT&)=nullptr;
    void RecoverSoftware()
    {
        FlushStockNano();
        if(!g_softwareRecovery || g_recovering || !g_frameOmitted || !HardwareFrameBridge::TrackingActive())return;g_recovering=true;
        try{g_softwareRecovery();}catch(...){InterlockedExchange(&g_forceCPU,1);}
        bool omitted=g_currentCandidate && g_candidate.cpuSkipped;
        for(const auto& layer:g_layers)omitted=omitted || layer.cpuSkipped;
        if(!omitted)g_frameOmitted=false;
        g_recovering=false;
    }
    bool g_pieceOwned=false,g_pieceStack[16]={},g_pieceReplaced=false,g_pieceReplacedStack[16]={};unsigned g_pieceDepth=0;
    unsigned g_gridColumns=0,g_gridRows=0,g_visit=0;
    int LayerCellSize()
    {
#ifdef TADR_MODEL_TEST
        if(g_testR33Burst)return 64;
#endif
        return 16;
    }
    std::vector<std::vector<unsigned>> g_layerGrid;
    std::vector<unsigned> g_layerVisits;
    size_t g_layerBytes=0;
    std::unordered_map<const void*,size_t> g_replayLayers;
    bool g_identifiedOverlay=false; // Preview layers can also carry an identity.
    void Log(const char* format,...);
    DWORD g_trackingThread=0;
    volatile LONG g_sceneCaptureEnabled=0;
    SRWLOCK g_archiveLock=SRWLOCK_INIT;std::shared_ptr<const WorldFrame> g_archiveFrame;ArchiveMeta g_archiveMeta;
    double g_archiveWorstMs=0,g_archiveWorstCompose=0,g_archiveWorstSubmit=0;unsigned g_archiveWorstFrame=0;
    std::vector<RecoveryOp> g_recoveryOps;
    void TraceRecovery(const Layer& layer,const RECT* region,bool overlay)
    {
        if(!g_sceneCaptureEnabled || g_recoveryOps.size()>=65536 || g_layers.empty())return;
        uintptr_t address=reinterpret_cast<uintptr_t>(&layer),begin=reinterpret_cast<uintptr_t>(g_layers.data());
        if(address<begin || address-begin>=g_layers.size()*sizeof(Layer) || (address-begin)%sizeof(Layer))return;
        try{RecoveryOp op;op.layer=static_cast<unsigned>((address-begin)/sizeof(Layer));op.overlay=overlay?1:0;op.bounds=region?*region:layer.rect;op.copied=g_tracking.copied;g_recoveryOps.push_back(op);}catch(...){}
    }
    void ConsiderCapturedScene(const std::shared_ptr<const WorldFrame>& frame,unsigned width,unsigned height,double submitMs)
    {
        double score=(std::max)(frame?frame->composeMs:0.0,submitMs);
        if(!g_sceneCaptureEnabled || !frame || frame->frame<=1000 || score<=10 || (frame->subjects<32 && frame->layers.size()<256))return;
        AcquireSRWLockExclusive(&g_archiveLock);
        if(score>g_archiveWorstMs){g_archiveWorstMs=score;g_archiveWorstFrame=frame->frame;g_archiveWorstCompose=frame->composeMs;g_archiveWorstSubmit=submitMs;}
        if(g_sceneCaptureEnabled && (!g_archiveFrame || score>g_archiveMeta.score)){g_archiveFrame=frame;g_archiveMeta.width=width;g_archiveMeta.height=height;g_archiveMeta.score=score;}
        ReleaseSRWLockExclusive(&g_archiveLock);
    }
    void SaveCapturedScene()
    {
        std::shared_ptr<const WorldFrame> frame;ArchiveMeta meta;
        AcquireSRWLockExclusive(&g_archiveLock);
        if(g_sceneCaptureEnabled && g_archiveFrame){InterlockedExchange(&g_sceneCaptureEnabled,0);frame=std::move(g_archiveFrame);meta.width=g_archiveMeta.width;meta.height=g_archiveMeta.height;meta.score=g_archiveMeta.score;}
        ReleaseSRWLockExclusive(&g_archiveLock);
        if(!frame)return;
        bool good=WriteSceneArchive("tdraw-models-scene.bin",*frame,meta,GetCurrentThreadId()==g_trackingThread);
        if(good)DeleteFileA("tdraw-models.capture");
        Log("SCENE-OUTLIER frame=%u scoreMs=%.3f composeMs=%.3f submitMs=%.3f capturePolicy=worstQualifiedFrame sameFrameStages=1",g_archiveWorstFrame,g_archiveWorstMs,g_archiveWorstCompose,g_archiveWorstSubmit);
        LARGE_INTEGER frequency;QueryPerformanceFrequency(&frequency);double ms=1000.0/frequency.QuadPart;const auto& costs=frame->modelCaptureCosts;
        Log("SCENE-COST frame=%u composeMs=%.3f nativePrepareMs=%.3f prepareIncludesUnitSnapshot=1 unitSnapshotMs=%.3f effectSnapshotMs=%.3f spriteSnapshotMs=%.3f recoveryMs=%.3f overlayRecoveryMs=%.3f finalSnapshotMs=%.3f composeThreadCycles=%llu cycleScope=engine-thread-not-milliseconds recoveryCalls=%u effectRasterizations=%u stampMs=%.3f lookupMs=%.3f buildMs=%.3f assetRequests=%llu assetMisses=%llu assetEvictions=%llu",
            frame->frame,frame->composeMs,frame->nativePrepareMs,frame->unitSnapshotMs,frame->effectSnapshotMs,frame->spriteSnapshotMs,frame->recoveryMs,frame->overlayRecoveryMs,frame->finalSnapshotMs,frame->composeThreadCycles,frame->recoveryCalls,frame->effectRasterizations,costs.stampTicks*ms,costs.lookupTicks*ms,costs.buildTicks*ms,costs.requests,costs.misses,costs.evictions);
        Log("SCENE-ARCHIVE saved=%u frame=%u size=%ux%u output=%ux%u scoreMs=%.3f file=tdraw-models-scene.bin pointers=0 normalExitOrMenuOnly=1",good,frame->frame,frame->width,frame->height,meta.width,meta.height,meta.score);
    }

    ModelCapture::CaptureProfile g_modelCaptureBegin;
    uint64_t g_surfaceLockTicks[3]={},g_surfacePresentTicks=0;unsigned g_surfacePresentFrame=0;
    // Thread cycles distinguish elapsed stalls from busy work without guessing
    // a CPU clock frequency. Query only while an owned diagnostic capture is armed.
    unsigned long long ComposeThreadCycles()
    {
        using Query=BOOL(WINAPI*)(HANDLE,PULONG64);
        static const Query query=reinterpret_cast<Query>(GetProcAddress(GetModuleHandleA("kernel32.dll"),"QueryThreadCycleTime"));
        ULONG64 cycles=0;return query && query(GetCurrentThread(),&cycles)?cycles:0;
    }
    unsigned long long g_composeCycleBegin=0;double g_nativePrepareMs=0;
    LARGE_INTEGER g_composeStart={};double g_unitSnapshotMs=0,g_effectSnapshotMs=0,g_spriteSnapshotMs=0;double g_overlayRecoveryMs=0;unsigned g_effectRasterizations=0,g_effectTileHits=0;double g_recoveryMs=0;unsigned g_recoveryCalls=0,g_recoveryCaches=0;unsigned long long g_recoveryPixels=0;
    double Since(LARGE_INTEGER begin)
    {static LARGE_INTEGER frequency={};if(!frequency.QuadPart)QueryPerformanceFrequency(&frequency);LARGE_INTEGER now;QueryPerformanceCounter(&now);return begin.QuadPart?(now.QuadPart-begin.QuadPart)*1000.0/frequency.QuadPart:0;}
    void AdvanceStockNanoEpoch()
    {if(++g_stockNano.epoch==0){for(auto& tile:g_stockNano.storage)tile.epoch=0;g_stockNano.epoch=1;}}
    void PrepareStockNano(const void* pixels,unsigned width,unsigned height,int pitch)
    {
        g_stockNano.pixels=nullptr;g_stockNano.count=0;g_stockNano.profile=StockNanoProfile();
        if(static_cast<size_t>(width)*height>16*1024*1024)return;
        unsigned columns=(width+15)/16,count=columns*((height+15)/16);
        try
        {
            g_stockNano.storage.resize(count);g_stockNano.order.resize(count);AdvanceStockNanoEpoch();
            g_stockNano.tiles=g_stockNano.storage.data();g_stockNano.dirty=g_stockNano.order.data();g_stockNano.capacity=count;
            g_stockNano.width=width;g_stockNano.height=height;g_stockNano.columns=columns;g_stockNano.pitch=pitch;g_stockNano.pixels=static_cast<const BYTE*>(pixels);
        }
        catch(...){g_stockNano.tiles=nullptr;g_stockNano.dirty=nullptr;g_stockNano.capacity=0;}
    }
    struct RecoveryTimer
    {
        LARGE_INTEGER begin={};RecoveryTimer(){QueryPerformanceCounter(&begin);++g_recoveryCalls;}
        ~RecoveryTimer(){g_recoveryMs+=Since(begin);}
    };
    template<class Visitor> bool VisitLayers(const RECT& bounds,Visitor visitor)
    {
        if(!g_gridColumns || !g_gridRows || bounds.right<=0 || bounds.bottom<=0 || bounds.left>=static_cast<LONG>(g_gridColumns*LayerCellSize()) || bounds.top>=static_cast<LONG>(g_gridRows*LayerCellSize()))return false;
        LONG left=(std::max)(0L,bounds.left)/LayerCellSize(),top=(std::max)(0L,bounds.top)/LayerCellSize();
        LONG right=(std::min)(static_cast<LONG>(g_gridColumns-1),(bounds.right-1)/LayerCellSize());
        LONG bottom=(std::min)(static_cast<LONG>(g_gridRows-1),(bounds.bottom-1)/LayerCellSize());
        if(++g_visit==0){std::fill(g_layerVisits.begin(),g_layerVisits.end(),0);++g_visit;}
        for(LONG y=top;y<=bottom;++y)for(LONG x=left;x<=right;++x)
            for(unsigned index:g_layerGrid[y*g_gridColumns+x])
                if(g_layerVisits[index]!=g_visit){g_layerVisits[index]=g_visit;if(visitor(index))return true;}
        return false;
    }
#ifdef TADR_MODEL_TEST
    void ReindexSmokeLayers()
    {
        for(auto& bucket:g_layerGrid)bucket.clear();g_layerVisits.assign(g_layers.size(),0);
        for(unsigned i=0;i<g_layers.size();++i)
        {
            const RECT& r=g_layers[i].rect;
            for(LONG y=(std::max)(0L,r.top/LayerCellSize());y<=(std::min)(static_cast<LONG>(g_gridRows)-1,(r.bottom-1)/LayerCellSize());++y)
                for(LONG x=(std::max)(0L,r.left/LayerCellSize());x<=(std::min)(static_cast<LONG>(g_gridColumns)-1,(r.right-1)/LayerCellSize());++x)g_layerGrid[y*g_gridColumns+x].push_back(i);
        }
    }
#endif
    SRWLOCK g_mailboxLock=SRWLOCK_INIT;
    std::shared_ptr<const WorldFrame> g_pendingFrame,g_worldFrame;
    std::shared_ptr<const PostSimulationScene::Packet> g_pendingSimulationAudit,g_simulationAudit;
    volatile LONG g_simulationAuditReady=0;
    std::shared_ptr<WorldFrame> g_framePool[4];
    std::shared_ptr<WorldFrame> AcquireFrameSlot()
    {
        // The backend can obtain a slot only through the mailbox. A sole pool
        // reference proves nobody is reading it; three slots bound memory use.
        std::shared_ptr<WorldFrame> result;
        AcquireSRWLockExclusive(&g_mailboxLock);
        for(unsigned i=0;i<(g_sceneCaptureEnabled?4u:3u);++i){auto& slot=g_framePool[i];if(slot && slot.use_count()==1){result=slot;break;}}
        ReleaseSRWLockExclusive(&g_mailboxLock);
        if(result)return result;
        for(unsigned i=0;i<(g_sceneCaptureEnabled?4u:3u);++i){auto& slot=g_framePool[i];if(!slot){slot=std::make_shared<WorldFrame>();return slot;}}
        return nullptr;
    }
    volatile LONG g_candidateReady=0;
    unsigned g_readyFrame=0;
    Placement g_placement;
    DWORD g_placementAt=0;
    unsigned g_frameSequence=0,g_mismatchLogs=0,g_copyLogs=0,g_lockLogs=0,g_placementLogs=0;
    struct Api
    {
        void (APIENTRY *GenFramebuffers)(GLsizei,GLuint*);
        void (APIENTRY *DeleteFramebuffers)(GLsizei,const GLuint*);
        void (APIENTRY *BindFramebuffer)(GLenum,GLuint);
        void (APIENTRY *FramebufferTexture2D)(GLenum,GLenum,GLenum,GLuint,GLint);
        GLenum (APIENTRY *CheckFramebufferStatus)(GLenum);
        void (APIENTRY *GenRenderbuffers)(GLsizei,GLuint*);
        void (APIENTRY *DeleteRenderbuffers)(GLsizei,const GLuint*);
        void (APIENTRY *BindRenderbuffer)(GLenum,GLuint);
        void (APIENTRY *RenderbufferStorage)(GLenum,GLenum,GLsizei,GLsizei);
        void (APIENTRY *FramebufferRenderbuffer)(GLenum,GLenum,GLenum,GLuint);
        GLuint (APIENTRY *CreateShader)(GLenum);
        void (APIENTRY *ShaderSource)(GLuint,GLsizei,const char* const*,const GLint*);
        void (APIENTRY *CompileShader)(GLuint);
        void (APIENTRY *GetShaderiv)(GLuint,GLenum,GLint*);
        void (APIENTRY *GetShaderInfoLog)(GLuint,GLsizei,GLsizei*,char*);
        void (APIENTRY *DeleteShader)(GLuint);
        void (APIENTRY *DeleteProgram)(GLuint);
        void (APIENTRY *DeleteBuffers)(GLsizei,const GLuint*);
        void (APIENTRY *DeleteVertexArrays)(GLsizei,const GLuint*);
        void (APIENTRY *DeleteQueries)(GLsizei,const GLuint*);
        GLuint (APIENTRY *CreateProgram)();
        void (APIENTRY *AttachShader)(GLuint,GLuint);
        void (APIENTRY *LinkProgram)(GLuint);
        void (APIENTRY *GetProgramiv)(GLuint,GLenum,GLint*);
        void (APIENTRY *UseProgram)(GLuint);
        GLint (APIENTRY *GetUniformLocation)(GLuint,const char*);
        void (APIENTRY *Uniform1i)(GLint,GLint);
        void (APIENTRY *Uniform1f)(GLint,GLfloat);
        void (APIENTRY *Uniform2f)(GLint,GLfloat,GLfloat);
        void (APIENTRY *ActiveTexture)(GLenum);
        void (APIENTRY *ClientActiveTexture)(GLenum);
        void (APIENTRY *MultiTexCoord4f)(GLenum,GLfloat,GLfloat,GLfloat,GLfloat);
        void (APIENTRY *BindBuffer)(GLenum,GLuint);
        void (APIENTRY *GenBuffers)(GLsizei,GLuint*);
        void (APIENTRY *BufferData)(GLenum,ptrdiff_t,const void*,GLenum);
        void (APIENTRY *GenVertexArrays)(GLsizei,GLuint*);
        void (APIENTRY *BindVertexArray)(GLuint);
        void (APIENTRY *BlendEquation)(GLenum);
        void (APIENTRY *GenQueries)(GLsizei,GLuint*);
        void (APIENTRY *BeginQuery)(GLenum,GLuint);
        void (APIENTRY *EndQuery)(GLenum);
        void (APIENTRY *GetQueryiv)(GLenum,GLenum,GLint*);
        void (APIENTRY *GetQueryObjectiv)(GLuint,GLenum,GLint*);
        void (APIENTRY *GetQueryObjectui64v)(GLuint,GLenum,unsigned long long*);
    };
    struct Renderer
    {
        struct Uploaded {GLuint name=0;unsigned width=0,height=0;std::vector<BYTE> pixels;};
        struct TileStamp;
        struct CachedImage {std::shared_ptr<TileStamp> reuseStamp;GLuint fbo=0,color=0,depth=0,background=0,mask=0,reference=0;unsigned width=0,height=0,scale=4,scaleY=4,seen=0;unsigned long long serial=0;};
        Api api={}; HGLRC context=NULL;
        GLuint namespaceCookie=0;std::array<DWORD,8> namespaceToken={};
        struct SpriteTexture {std::shared_ptr<const Sprite> sprite;GLuint texture=0;unsigned seen=0;std::list<const Sprite*>::iterator lru;};
        std::list<const Sprite*> spriteLru;
        std::map<const Sprite*,SpriteTexture> sprites;size_t spriteBytes=0;unsigned spriteClock=0,spriteUploads=0;
        GLuint spriteProgram=0,spriteMask=0,lineProgram=0,blendPalette=0;
        struct BlendPalette {std::weak_ptr<const std::vector<BYTE>> table;std::array<DWORD,256> palette={};std::array<float,1024> rgba={};};
        std::list<BlendPalette> blendPalettes;std::array<float,1024> blendUploaded={};bool haveBlendPalette=false;
        GLint spriteSize=-1,spriteKey=-1,spriteOpacity=-1,spriteLighting=-1,spriteMasked=-1;
        unsigned spriteMaskUploads=0;
        struct AtlasSprite {std::shared_ptr<const Sprite> sprite;unsigned x=0,y=0;};
        std::map<const Sprite*,AtlasSprite> atlasSprites;
        std::vector<BYTE> atlasEligible;
        GLuint atlasTexture=0,atlasProgram=0;unsigned atlasDimension=0,atlasX=0,atlasY=0,atlasRow=0,atlasUploads=0,atlasResets=0,atlasStorageAllocations=0;
        GLint atlasSize=-1,atlasLighting=-1;bool atlasDisabled=false;
        struct AtlasAddition {std::shared_ptr<const Sprite> sprite;unsigned x=0,y=0;};
        std::vector<std::shared_ptr<const Sprite>> atlasNeeded;std::vector<AtlasAddition> atlasAdditions;
        std::vector<BYTE> atlasPixels;std::vector<size_t> maskOrder;
        unsigned atlasUploadCalls=0,atlasUploadBytes=0,maskUploadBytes=0,maskUploadSkips=0,maskUploadCalls=0,maskPitch=0,maskRowsCached=0;double atlasUploadMs=0,maskUploadMs=0,scratchAllocationMs=0;
        struct AtlasMask {unsigned x=0,y=0;bool masked=false;};
        std::vector<AtlasMask> atlasMasks;std::vector<BYTE> atlasMaskData,maskRowScratch,maskUploadScratch;
        std::vector<unsigned> maskDirtyLeft,maskDirtyRight;
        GLuint atlasMaskTexture=0;unsigned atlasMaskHeight=0,atlasMaskUploads=0,atlasMaskQuads=0,atlasLineQuads=0,maskPacking=1;GLint atlasMaskSize=-1,atlasMaskPacking=-1;GLint atlasPageSize[4]={};bool atlasMaskDisabled=false;
        unsigned spriteDraws=0,atlasDraws=0,atlasQuads=0;
        unsigned long long atlasOriginalPixels=0,atlasRasterPixels=0;
        GLuint program=0,composite=0,fbo=0,color=0,depth=0,palette=0,shade=0,reference=0;
        GLuint worldFbo=0,worldColor=0,worldIndices=0,background=0,mask=0,indexProgram=0,scaleProgram=0,nanoProgram=0;
        std::vector<BYTE> baseIndices;unsigned baseWidth=0,baseHeight=0;
        bool baseIndexValid=false,baseCacheDisabled=false,sourceBaseValid=false,havePalettePixels=false;
        std::array<DWORD,256> palettePixels={},sourcePalette={};
        size_t baseUploadBytes=0,baseCheckBytes=0,baseSourcePixels=0;unsigned baseUploadCalls=0,baseSourceDraws=0,baseRectCount=0,baseRetryFrames=0;RECT baseRects[8]={};bool baseFullUpload=false;
        struct NanoVertex {float u,v;BYTE r,g,b,a;float x,y,z;};
        std::vector<NanoVertex> nanoVertices;unsigned nanoDraws=0,nanoRenderedPoints=0;GLuint nanoVao=0,nanoBuffer=0;
        GLuint sourceFbo=0,sourceColor=0;unsigned sourceWidth=0,sourceHeight=0;
        struct EffectTile {int page=-1;unsigned x=0,y=0,width=0,height=0,scale=1,scaleY=1;RECT crop={};};
        struct TileStamp {EffectTile tile;std::vector<BYTE> bytes;std::vector<std::weak_ptr<const GpuModels::Mesh>> meshes;size_t ownedBytes=0;};
        struct EffectPage {GLuint fbo=0,color=0,depth=0;unsigned width=0,height=0;std::vector<TileStamp> stamps;};
        std::vector<EffectTile> effectTiles;std::map<const Layer*,RECT> modelCrops;EffectPage effectPages[4];bool effectAtlasDisabled=false;
        unsigned effectAtlasModels=0,effectAtlasPages=0,effectAtlasAllocations=0,effectAtlasQuads=0,modelAtlasChunks=0;size_t modelAtlasEnd=0;unsigned instancedDraws=0,instancedModels=0,mergedEffectDraws=0,mergedEffectModels=0;
        unsigned tileHits=0,tileMisses=0,tileClears=0;size_t tileStampBytes=0;
        bool localTravel=false;
        int motionCopyX=0,motionCopyY=0;
        unsigned worldWidth=0,worldHeight=0,worldFrame=0;
        GLuint testOutputFbo=0,testOutputColor=0;
        std::vector<Uploaded> textures;
        std::map<const void*,CachedImage> images;
        // Size classes keep a large model from inflating every aircraft clear.
        // Four ordinary targets are bounded by 64/128/256/512 source pixels;
        // oversized effects retain their separate, budget-limited target.
        CachedImage skeletalScratch[4],skeletalLargeScratch;
        CachedImage shadowScratch[4],shadowLargeScratch;
        bool scratchTarget=false;
        unsigned scratchAllocations=0;
        std::map<unsigned long long,std::vector<Uploaded>> materials;
        size_t imageBytes=0,materialBytes=0;
        unsigned imageClock=0,unitRenders=0,textureUploads=0;
        double baseCpuMs=0,boundsCpuMs=0,spritePrepCpuMs=0,modelPrepCpuMs=0,orderedCpuMs=0;
        unsigned width=0,height=0;
        unsigned scale=4,scaleY=4;
        GLint maxTextureSize=0;
        unsigned long long serial=0;
        bool ready=false,failed=false;
        GLuint queries[2]={};bool pending[2]={};unsigned queryNext=0;
        unsigned long long querySerial[2]={},gpuNs=0,gpuSerial=0;unsigned queryFrame[2]={},gpuFrame=0;
        bool queryRerender[2]={},gpuRerender=false;
        Placement placement;
    } g_renderer;
    std::shared_ptr<const HardwareFrameBridge::Unit> g_mailbox;
    struct PublishedUnit {std::weak_ptr<const HardwareFrameBridge::Unit> unit;unsigned long long serial=0;unsigned seen=0;};
    std::map<const void*,PublishedUnit> g_unitPackets;
    unsigned long long g_serial=0;
    DWORD g_publishedAt=0;
    volatile LONG g_armed=0;
    volatile LONG g_sessionActive=0,g_sessionEpoch=0;LONG g_renderEpoch=0;
    volatile LONG g_show=1;
    volatile LONG g_mark=1;
    volatile LONG g_world=0,g_sceneHardware=1,g_worldComposeGate=0,g_worldPercent=-1,g_legacyUnits=0,g_allUnits=0,g_nativeCount=0,g_visibleCount=0;
    inline void SyncWorldComposeGate()
    {
        const LONG active=(g_tracking.active &&
            InterlockedCompareExchange(&g_armed,0,0)!=0 &&
            InterlockedCompareExchange(&g_sceneHardware,0,0)!=0)?1:0;
        InterlockedExchange(&g_worldComposeGate,active);
    }
    inline void SyncHardwareCursorGate()
    {
#if HARDWARE_RENDERER_ENABLE && !defined(TADR_MODEL_TEST)
        const LONG observe=(InterlockedCompareExchange(&g_sessionActive,0,0)!=0 &&
            InterlockedCompareExchange(&g_sceneHardware,0,0)!=0 &&
            InterlockedCompareExchange(&g_nativeVulkanActive,0,0)!=0)?1:0;
        InterlockedExchange(&g_hwCursorObserveFlip,observe);
#endif
    }
    // Conservative union of admitted rectangles minus all later stock writes.
    // Empty queries can bypass the layer grid even when admission is full.
#include "ModelCoverageBits.inl"
    WorldCoverageBits g_ownershipBits;
    NativeSolidRectDispatch::State g_fastRectGate={};
#ifdef TADR_MODEL_TEST
    std::vector<BYTE> g_ownershipMap; // exact R29 comparator only
#endif
    size_t g_ownershipLayers=0;bool g_ownershipReady=false,g_ownershipOutsideCanvas=false;unsigned g_emptyOverlapRejects=0;
    inline void SyncFastRectGate()
    {
#ifdef TADR_MODEL_TEST
        if(!PackedWorldCoverage() || g_testR21Mode || g_testNoOwnershipMap)
        {
            g_fastRectGate.active=0;
            g_fastRectGate.gafFastActive=0;
            return;
        }
#endif
        const bool baseOk=g_candidateReady && g_tracking.active && !g_currentCandidate &&
            !g_pieceOwned && !g_previewDrawing && !g_nanoDrawing && g_ownershipReady && !g_ownershipOutsideCanvas &&
            g_layers.size()==g_ownershipLayers && InterlockedCompareExchange(&g_allUnits,0,0)!=0 &&
            g_ownershipBits.Data()!=nullptr && g_ownershipBits.Pitch()!=0;
        const bool preCopy=baseOk && !g_tracking.copied && g_tracking.pixels!=nullptr &&
            g_tracking.pitch>0 && g_tracking.canvasWidth>0 && g_tracking.canvasHeight>0;
        const bool postCopyZeroOffset=baseOk && g_tracking.copied && g_tracking.copyFinished &&
            g_tracking.copyX==0 && g_tracking.copyY==0 && g_tracking.display!=nullptr &&
            g_tracking.displayPitch>0 && g_tracking.displayWidth==g_tracking.canvasWidth &&
            g_tracking.displayHeight==g_tracking.canvasHeight;
        if(!preCopy && !postCopyZeroOffset)
        {
            g_fastRectGate.active=0;
            g_fastRectGate.gafFastActive=0;
            return;
        }
        g_fastRectGate.threadId=g_trackingThread;
        if(preCopy)
        {
            g_fastRectGate.pixels=reinterpret_cast<uintptr_t>(g_tracking.pixels);
            g_fastRectGate.surfaceBytes=static_cast<DWORD>(static_cast<size_t>(g_tracking.pitch)*g_tracking.placement.height);
            g_fastRectGate.pitch=g_tracking.pitch;
        }
        else
        {
            g_fastRectGate.pixels=reinterpret_cast<uintptr_t>(g_tracking.display);
            g_fastRectGate.surfaceBytes=static_cast<DWORD>(static_cast<size_t>(g_tracking.displayPitch)*g_tracking.displayHeight);
            g_fastRectGate.pitch=g_tracking.displayPitch;
        }
        g_fastRectGate.width=static_cast<LONG>(g_tracking.canvasWidth);
        g_fastRectGate.height=static_cast<LONG>(g_tracking.canvasHeight);
        g_fastRectGate.ownerWords=g_ownershipBits.Data();
        g_fastRectGate.ownerPitchBytes=g_ownershipBits.Pitch()*sizeof(DWORD);
        g_fastRectGate.active=1;
        g_fastRectGate.gafFastActive=(preCopy && !g_retainFrame && !g_tracking.subject)?1:0;
    }
    void ClearWorldCoverage()
    {
        g_ownershipOutsideCanvas=false;
#ifdef TADR_MODEL_TEST
        if(!PackedWorldCoverage()){std::fill(g_ownershipMap.begin(),g_ownershipMap.end(),BYTE(0));return;}
#endif
        g_ownershipBits.Clear();
    }
    size_t WorldCoverageBytes()
    {
#ifdef TADR_MODEL_TEST
        if(!PackedWorldCoverage())return g_ownershipMap.size();
#endif
        return g_ownershipBits.Bytes();
    }
    void SetOwnershipRect(RECT rect,BYTE value)
    {
        if(!g_ownershipReady)return;OffsetRect(&rect,g_tracking.copied?-g_tracking.copyX:0,g_tracking.copied?-g_tracking.copyY:0);
        if(value && rect.left<rect.right && rect.top<rect.bottom &&
            (rect.left<0 || rect.top<0 || rect.right>static_cast<LONG>(g_tracking.canvasWidth) || rect.bottom>static_cast<LONG>(g_tracking.canvasHeight)))
            g_ownershipOutsideCanvas=true;
        RECT canvas={0,0,static_cast<LONG>(g_tracking.canvasWidth),static_cast<LONG>(g_tracking.canvasHeight)};if(!IntersectRect(&rect,&rect,&canvas))return;
#ifdef TADR_MODEL_TEST
        if(!PackedWorldCoverage()){for(LONG y=rect.top;y<rect.bottom;++y)memset(g_ownershipMap.data()+static_cast<size_t>(y)*g_tracking.canvasWidth+rect.left,value,rect.right-rect.left);return;}
#endif
        g_ownershipBits.Set(rect,value!=0);
    }
    unsigned g_windowNanoFlushes=0;
    double g_windowNanoFlushMs=0;
    bool EmptyOwnership(const RECT& rect);
    void FlushStockNano()
    {
        if(!g_stockNano.count || g_stockNano.flushing || GetCurrentThreadId()!=g_trackingThread)return;
        struct Finish
        {
            LARGE_INTEGER start;Finish(){QueryPerformanceCounter(&start);g_stockNano.flushing=true;++g_stockNano.profile.flushes;++g_windowNanoFlushes;}
            ~Finish(){const double ms=Since(start);g_stockNano.flushing=false;g_stockNano.profile.flushMs+=ms;g_windowNanoFlushMs+=ms;AdvanceStockNanoEpoch();}
        } finish;
        unsigned count=g_stockNano.count;g_stockNano.count=0;
        const bool directGrid=(LayerCellSize()==16);
        for(unsigned n=0;n<count;++n)
        {
            unsigned key=g_stockNano.dirty[n];const auto& tile=g_stockNano.tiles[key];
            const unsigned tx=key%g_stockNano.columns,ty=key/g_stockNano.columns;
            LONG x=static_cast<LONG>(tx*16),y=static_cast<LONG>(ty*16);
            RECT tileBounds={x,y,x+16,y+16};
            if(EmptyOwnership(tileBounds))continue;
            RECT spans[128];unsigned total=0;
            RECT spanBox={x+16,y+16,x,y};
            for(unsigned row=0;row<16;)
            {
                unsigned bits=tile.rows[row],end=row+1;while(end<16 && tile.rows[end]==bits)++end;
                while(bits)
                {
                    unsigned long first=0;_BitScanForward(&first,bits);unsigned right=first+1;while(right<16 && (bits&(1u<<right)))++right;
                    RECT span={x+static_cast<LONG>(first),y+static_cast<LONG>(row),x+static_cast<LONG>(right),y+static_cast<LONG>(end)};
                    if(span.left<spanBox.left)spanBox.left=span.left;
                    if(span.top<spanBox.top)spanBox.top=span.top;
                    if(span.right>spanBox.right)spanBox.right=span.right;
                    if(span.bottom>spanBox.bottom)spanBox.bottom=span.bottom;
                    spans[total++]=span;
                    bits&=~(((1u<<(right-first))-1u)<<first);
                }
                row=end;
            }
            if(!total)continue;
            auto exclude=[&](Layer& layer)
            {
                RECT hit;if(!layer.unit || !layer.draw || !IntersectRect(&hit,&spanBox,&layer.rect))return;
                if(layer.mask.Compact())
                {
                    RECT local=hit;OffsetRect(&local,-layer.rect.left,-layer.rect.top);
                    RECT activeHit;if(!IntersectRect(&activeHit,&local,&layer.mask.Bounds()))return;
                }
                for(unsigned i=0;i<total;++i)if(IntersectRect(&hit,&spans[i],&layer.rect))
                {OffsetRect(&hit,-layer.rect.left,-layer.rect.top);layer.mask.Erase(hit,layer.unit->width);}
            };
            if(g_currentCandidate || !g_allUnits)exclude(g_candidate);
            if(directGrid && tx<g_gridColumns && ty<g_gridRows)
            {
                for(unsigned index:g_layerGrid[ty*g_gridColumns+tx])exclude(g_layers[index]);
            }
            else VisitLayers(tileBounds,[&](unsigned index){exclude(g_layers[index]);return false;});
            for(unsigned i=0;i<total;++i)SetOwnershipRect(spans[i],0);
            g_stockNano.profile.spans+=total;
        }
        SyncFastRectGate();
    }
    void FlushStockNanoIfOverlaps(const RECT& bounds)
    {
        if(!g_stockNano.count)return;
        if(bounds.right<=g_stockNano.dirtyMinX || bounds.left>=g_stockNano.dirtyMaxX ||
            bounds.bottom<=g_stockNano.dirtyMinY || bounds.top>=g_stockNano.dirtyMaxY)return;
        if(g_stockNano.tiles && g_stockNano.columns && g_stockNano.height)
        {
            const LONG cx0=(std::max)(0L,bounds.left)>>4;
            const LONG cy0=(std::max)(0L,bounds.top)>>4;
            const LONG cx1=(std::min)(static_cast<LONG>(g_stockNano.columns)-1,(bounds.right-1)>>4);
            const LONG cy1=(std::min)(static_cast<LONG>((g_stockNano.height+15)/16)-1,(bounds.bottom-1)>>4);
            if(cx0<=cx1 && cy0<=cy1 && static_cast<size_t>(cx1-cx0+1)*(cy1-cy0+1)<=64)
            {
                bool hit=false;
                for(LONG ty=cy0;ty<=cy1 && !hit;++ty)
                {
                    const unsigned row=static_cast<unsigned>(ty)*g_stockNano.columns;
                    for(LONG tx=cx0;tx<=cx1;++tx)
                        if(g_stockNano.tiles[row+static_cast<unsigned>(tx)].epoch==g_stockNano.epoch){hit=true;break;}
                }
                if(!hit)return;
            }
        }
        FlushStockNano();
    }
    void IncludeLatestOwnership()
    {
        if(!g_ownershipReady || g_layers.empty())return;
        if(g_layers.size()!=g_ownershipLayers+1){ClearWorldCoverage();for(const auto& layer:g_layers)SetOwnershipRect(LayerCoverageBounds(layer),255);}
        else SetOwnershipRect(LayerCoverageBounds(g_layers.back()),255);g_ownershipLayers=g_layers.size();
        SyncFastRectGate();
    }
    bool EmptyOwnership(LONG left,LONG top,LONG right,LONG bottom)
    {
#ifdef TADR_MODEL_TEST
        if(g_testR21Mode || g_testNoOwnershipMap)return false;
#endif
        if(!g_ownershipReady || g_currentCandidate || g_layers.size()!=g_ownershipLayers || !InterlockedCompareExchange(&g_allUnits,0,0))return false;
        if(left>right || top>bottom)return false;
        if(g_tracking.copied)
        {
            left-=g_tracking.copyX;right-=g_tracking.copyX;
            top-=g_tracking.copyY;bottom-=g_tracking.copyY;
        }
        if(g_ownershipOutsideCanvas &&
            (left<0 || top<0 || right>static_cast<LONG>(g_tracking.canvasWidth) || bottom>static_cast<LONG>(g_tracking.canvasHeight)))
            return false;
        if(left<0)left=0;if(top<0)top=0;
        if(right>static_cast<LONG>(g_tracking.canvasWidth))right=static_cast<LONG>(g_tracking.canvasWidth);
        if(bottom>static_cast<LONG>(g_tracking.canvasHeight))bottom=static_cast<LONG>(g_tracking.canvasHeight);
        if(left>=right || top>=bottom)return true;
#ifdef TADR_MODEL_TEST
        if(!PackedWorldCoverage())
        {
            for(LONG y=top;y<bottom;++y)
                if(memchr(g_ownershipMap.data()+static_cast<size_t>(y)*g_tracking.canvasWidth+left,255,right-left))return false;
        }
        else
#endif
        if(g_ownershipBits.Any(left,top,right,bottom))return false;
        ++g_emptyOverlapRejects;return true;
    }
    bool EmptyOwnership(const RECT& rect){return EmptyOwnership(rect.left,rect.top,rect.right,rect.bottom);}
    volatile LONG g_presentedCounts=0;
    volatile LONG g_presentFps10=0,g_worstPresentMs10=0;
    void PresentedCounts(unsigned native,unsigned subjects)
    {InterlockedExchange(&g_presentedCounts,static_cast<LONG>(((std::min)(subjects,65535u)<<16)|(std::min)(native,65535u)));}
    DWORD g_worldAt=0;
    const void* g_selected=NULL;
    DWORD g_selectedSeen=0,g_captureAt=0;
    HANDLE g_log=INVALID_HANDLE_VALUE;
    SRWLOCK g_logLock=SRWLOCK_INIT;
    constexpr size_t LogCapacity=128*1024;
    char g_logBuffers[2][LogCapacity];
    char* g_logIncoming=g_logBuffers[0];
    char* g_logOutgoing=g_logBuffers[1];
    size_t g_logBytes=0;
    volatile LONG g_logDropped=0;
    bool g_logPending=false;
    volatile LONG g_logLastPump=0;
    typedef BOOL (WINAPI *SwapProc)(HDC);
    SwapProc g_original=NULL;
    DWORD* g_swapSlot=NULL;
    unsigned g_swaps=0;
    double g_lastPresentIntervalMs=0;
    bool g_shaderInput=false; // Only set during the embedded render thread callback.
    volatile LONG g_backendTest=0,g_backendTestResult=0,g_benchmark=0,g_testSwapSequence=0,g_testStableStatus=0;
    struct LockTest {HANDLE started,finished;};
    DWORD WINAPI DisplayLockWorker(LPVOID context)
    {
        LockTest* test=static_cast<LockTest*>(context);SetEvent(test->started);
        HardwareFrameBridge::BeginDisplayLock();HardwareFrameBridge::ExternalDisplayWrite();
        HardwareFrameBridge::EndDisplayLock();SetEvent(test->finished);return 0;
    }
    void Log(const char* format,...);
    void TestBackendPixels(const WorldFrame& frame)
    {
        if(!InterlockedCompareExchange(&g_backendTest,0,0))return;
        if(g_swaps)InterlockedExchange(&g_testStableStatus,InterlockedCompareExchange(&g_worldPercent,0,0)>0 ? 1 : -1);
        GLint binding;glGetIntegerv(0x8CA6,&binding);
        BYTE rgba[4]={},screen[4]={};
        GLint viewport[4];glGetIntegerv(GL_VIEWPORT,viewport);
        // A hidden/offscreen window's default buffer can read as black. Verify
        // the exact final scale pass in an owned attachment on the real backend
        // context instead; normal gameplay never uses this diagnostic target.
        bool shaderInput=g_shaderInput && InterlockedCompareExchange(&g_backendTest,0,0)==2;
        if(!shaderInput)g_renderer.api.BindFramebuffer(FBO,g_renderer.testOutputFbo);
        const int sampleY=14*viewport[3]/frame.height;
        glReadPixels(viewport[0]+14*viewport[2]/frame.width,viewport[1]+(shaderInput?sampleY:viewport[3]-1-sampleY),1,1,GL_RGBA,GL_UNSIGNED_BYTE,screen);
        bool screenNative=screen[0]>180 && screen[1]>60 && screen[2]<20;
        g_renderer.api.BindFramebuffer(FBO,g_renderer.worldFbo);
        auto sample=[&](int x,int y,int r,int g,int b)
        {
            glReadPixels(x,frame.height-1-y,1,1,GL_RGBA,GL_UNSIGNED_BYTE,rgba);
            return rgba[0]==r && rgba[1]==g && rgba[2]==b;
        };
        bool geometry=sample(14,14,200,80,0),background=sample(25,11,0,0,200);
        bool second=frame.layers.size()==2 && sample(44,14,0,200,0);
        bool overlay=sample(12,22,0,200,0),ui=sample(2,30,200,80,0);
        bool aa=false;
        BYTE region[16*16*4]={};glReadPixels(10,frame.height-26,16,16,GL_RGBA,GL_UNSIGNED_BYTE,region);
        for(unsigned i=0;i<256;++i)if(region[i*4]>0 && region[i*4]<200 && region[i*4+2]>0)aa=true;
        g_renderer.api.BindFramebuffer(FBO,binding);
        if(!(geometry && second && background && overlay && ui && aa && screenNative))
            Log("BACKEND-TEST-PIXELS geometry=%u background=%u overlay=%u ui=%u aa=%u screen=%u screenRGB=%u,%u,%u viewport=%d,%d,%d,%d",geometry,background,overlay,ui,aa,screenNative,screen[0],screen[1],screen[2],viewport[0],viewport[1],viewport[2],viewport[3]);
        InterlockedExchange(&g_backendTestResult,geometry && second && background && overlay && ui && aa && screenNative ? 1 : -1);
    }

    void Log(const char* format,...)
    {
        if(g_log==INVALID_HANDLE_VALUE)return;
        char line[1024]; va_list args; va_start(args,format);
        int n=vsnprintf_s(line,sizeof(line)-3,_TRUNCATE,format,args); va_end(args);
        if(n<0)n=static_cast<int>(strlen(line));
        line[n++]='\r'; line[n++]='\n';
        if(!TryAcquireSRWLockExclusive(&g_logLock))
        {
            InterlockedIncrement(&g_logDropped);
            return;
        }
        if(g_log!=INVALID_HANDLE_VALUE)
        {
            if(static_cast<size_t>(n)<=LogCapacity-g_logBytes)
            {
                memcpy(g_logIncoming+g_logBytes,line,n);
                g_logBytes+=n;
            }
            else InterlockedIncrement(&g_logDropped);
        }
        ReleaseSRWLockExclusive(&g_logLock);
    }

    void WriteLogBatch(HANDLE file,const char* data,size_t bytes,DWORD dropped)
    {
        DWORD written=0;
        if(bytes)WriteFile(file,data,static_cast<DWORD>(bytes),&written,nullptr);
        if(dropped)
        {
            char line[72];
            int length=sprintf_s(line,"LOG-DROPPED lines=%lu boundedBuffer=1\r\n",dropped);
            if(length>0)WriteFile(file,line,static_cast<DWORD>(length),&written,nullptr);
        }
    }

    void CALLBACK DrainModelLog(PTP_CALLBACK_INSTANCE callback,void* context)
    {
        if(context)FreeLibraryWhenCallbackReturns(callback,static_cast<HMODULE>(context));
        AcquireSRWLockExclusive(&g_logLock);
        std::swap(g_logIncoming,g_logOutgoing);
        size_t bytes=g_logBytes;
        g_logBytes=0;
        DWORD dropped=static_cast<DWORD>(InterlockedExchange(&g_logDropped,0));
        HANDLE file=g_log;
        const char* output=g_logOutgoing;
        ReleaseSRWLockExclusive(&g_logLock);

        WriteLogBatch(file,output,bytes,dropped);

        AcquireSRWLockExclusive(&g_logLock);
        g_logPending=false;
        ReleaseSRWLockExclusive(&g_logLock);
    }

    void PumpModelLog()
    {
        DWORD now=GetTickCount();
        if(now-static_cast<DWORD>(InterlockedCompareExchange(&g_logLastPump,0,0))<250)return;
        if(!TryAcquireSRWLockExclusive(&g_logLock))return;
        bool submit=g_log!=INVALID_HANDLE_VALUE && !g_logPending &&
            now-static_cast<DWORD>(g_logLastPump)>=250 &&
            (g_logBytes!=0 || InterlockedCompareExchange(&g_logDropped,0,0)!=0);
        if(submit)g_logPending=true;
        InterlockedExchange(&g_logLastPump,static_cast<LONG>(now));
        ReleaseSRWLockExclusive(&g_logLock);
        if(!submit)return;

        // Take a reference only for this work item. Its callback releases it
        // after returning, so explicit DLL unload cannot race the writer.
#ifdef TADR_MODEL_TEST
        if(TrySubmitThreadpoolCallback(DrainModelLog,nullptr,nullptr))return;
#else
        HMODULE module=nullptr;
        const char* address=reinterpret_cast<const char*>(&DrainModelLog);
        if(GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,address,&module))
        {
            if(TrySubmitThreadpoolCallback(DrainModelLog,module,nullptr))return;
            FreeLibrary(module);
        }
#endif
        AcquireSRWLockExclusive(&g_logLock);
        g_logPending=false;
        ReleaseSRWLockExclusive(&g_logLock);
    }

    void CloseModelLog()
    {
        // Process detach runs under the loader lock. Never wait for the pool
        // or for a lock held by a thread that process termination can stop.
        if(!TryAcquireSRWLockExclusive(&g_logLock))return;
        HANDLE file=INVALID_HANDLE_VALUE;
        size_t bytes=0;
        DWORD dropped=0;
        if(!g_logPending && g_log!=INVALID_HANDLE_VALUE)
        {
            file=g_log;
            g_log=INVALID_HANDLE_VALUE;
            bytes=g_logBytes;
            g_logBytes=0;
            dropped=static_cast<DWORD>(InterlockedExchange(&g_logDropped,0));
        }
        ReleaseSRWLockExclusive(&g_logLock);
        if(file!=INVALID_HANDLE_VALUE)
        {
            WriteLogBatch(file,g_logIncoming,bytes,dropped);
            CloseHandle(file);
        }
    }
    bool CopyRows(BYTE* output,const BYTE* input,int pitch,const RECT& rect)
    {
        __try
        {
            for(LONG y=rect.top;y<rect.bottom;++y)
                memcpy(output+static_cast<size_t>(y-rect.top)*(rect.right-rect.left),input+static_cast<size_t>(y)*pitch+rect.left,rect.right-rect.left);
            return true;
        }
        __except(EXCEPTION_EXECUTE_HANDLER){return false;}
    }
    void Refused(const char* stage)
    {
        static unsigned count=0;
        if(++count<=12 || count%1000==0)
            Log("FALLBACK stage=%s frame=%u certified=%u candidate=%u pageGuards=0 copied=%u",stage,g_tracking.placement.frame,g_readyFrame,g_candidateReady,g_tracking.copied);
    }
    void CandidateBlit(const RECT& rect,const RECT& clip,unsigned width,unsigned height,bool nativeSource,int hotX,int hotY,BYTE key,bool omitCPU=false)
    {
        FlushStockNano();
        if(!InterlockedCompareExchange(&g_world,0,0) || !InterlockedCompareExchange(&g_sceneHardware,0,0))return;
        g_currentCandidate=false;g_candidateReady=!g_layers.empty();
        if(g_retainFrame)return; // Capture admission already retained a complete owned frame.
        if(InterlockedCompareExchange(&g_allUnits,0,0) && (!HasLayerRoom() || g_layerBytes+(omitCPU?NativeMaskCharge(width,height):static_cast<size_t>(width)*height*2)>64*1024*1024))
        {Refused("native-layer-budget");return;}
        unsigned blits=InterlockedCompareExchange(&g_allUnits,0,0) ? g_subjectBlits : g_tracking.placement.blits;
        if(!nativeSource || blits!=1 || g_readyFrame!=g_tracking.placement.frame ||
            rect.right-rect.left!=static_cast<LONG>(width) || rect.bottom-rect.top!=static_cast<LONG>(height))
        {Refused(!nativeSource ? "special-source" : blits!=1 ? "multiple-blits" : g_readyFrame!=g_tracking.placement.frame ? "uncertified-pose" : "clipped-source");return;}
        try
        {
            std::shared_ptr<const HardwareFrameBridge::Unit> unit;unsigned long long serial;
            AcquireSRWLockShared(&g_mailboxLock);unit=g_mailbox;serial=g_serial;ReleaseSRWLockShared(&g_mailboxLock);
            if(!unit || g_selected!=g_subjectIdentity || (unit->identityToken && unit->identityToken!=reinterpret_cast<uintptr_t>(g_subjectIdentity)))
            {Refused("packet-identity");return;}
            if(unit->key!=key){Refused("packet-metadata");return;}
            if(!unit->skinned && (rect.left<clip.left || rect.top<clip.top || rect.right>clip.right || rect.bottom>clip.bottom))
            {Refused("clipped-source");return;}
            bool expanded=unit->skinned && unit->sourceWidth;
            if(expanded ? (unit->sourceWidth!=width || unit->sourceHeight!=height || unit->sourceHotX!=hotX || unit->sourceHotY!=hotY) :
                (unit->width!=width || unit->height!=height || unit->hotX!=hotX || unit->hotY!=hotY)){Refused("packet-metadata");return;}
            RECT nativeRect=rect;
            if(expanded)
            {
                nativeRect.left+=hotX-unit->hotX;nativeRect.top+=hotY-unit->hotY;
                nativeRect.right=nativeRect.left+unit->width;nativeRect.bottom=nativeRect.top+unit->height;
            }
            WorldFrame next;next.identity=g_selected;next.width=g_tracking.placement.width;next.height=g_tracking.placement.height;
            next.displayEpoch=g_composingEpoch;next.frame=g_tracking.placement.frame;next.rect=nativeRect;next.unit=std::move(unit);next.serial=serial;next.cpuSkipped=omitCPU;
            RECT frame={0,0,static_cast<LONG>(next.width),static_cast<LONG>(next.height)},visible={};
            if(!IntersectRect(&visible,&nativeRect,&clip) || !IntersectRect(&visible,&visible,&frame))return;
            if(omitCPU && ModernEffectCapture()){RECT local=visible;OffsetRect(&local,-nativeRect.left,-nativeRect.top);next.mask.SetRect(next.unit->width,next.unit->height,local);}
            else
            {
            next.background.assign(static_cast<size_t>(next.unit->width)*next.unit->height,0);next.mask.assign(next.background.size(),0);
            if(EqualRect(&visible,&nativeRect))
            {
                if(!omitCPU && !CopyRows(next.background.data(),static_cast<const BYTE*>(g_tracking.pixels),g_tracking.pitch,visible)){Refused("background-copy");return;}
                std::fill(next.mask.begin(),next.mask.end(),BYTE(255));
            }
            else
            {
                std::vector<BYTE> rows;if(!omitCPU)rows.resize(static_cast<size_t>(visible.right-visible.left)*(visible.bottom-visible.top));
                if(!omitCPU && !CopyRows(rows.data(),static_cast<const BYTE*>(g_tracking.pixels),g_tracking.pitch,visible)){Refused("background-copy");return;}
                for(int y=visible.top;y<visible.bottom;++y)
                {
                    size_t at=static_cast<size_t>(y-nativeRect.top)*next.unit->width+visible.left-nativeRect.left;
                    if(!omitCPU)memcpy(next.background.data()+at,rows.data()+static_cast<size_t>(y-visible.top)*(visible.right-visible.left),visible.right-visible.left);
                    memset(next.mask.data()+at,255,visible.right-visible.left);
                }
            }
            }
            g_candidate=std::move(next);g_currentCandidate=true;g_candidateReady=true;g_fastRectGate.active=0;g_fastRectGate.gafFastActive=0;
        }
        catch(...){g_currentCandidate=false;g_candidateReady=!g_layers.empty();SyncFastRectGate();}
    }
    PROC Proc(const char* name)
    {
        PROC p=wglGetProcAddress(name); size_t v=reinterpret_cast<size_t>(p);
        return !p || v<=3 || v==static_cast<size_t>(-1) ? NULL : p;
    }
    bool Load(Api& a)
    {
        a.MultiTexCoord4f=reinterpret_cast<decltype(a.MultiTexCoord4f)>(Proc("glMultiTexCoord4f"));
#define LOAD(name) a.name=reinterpret_cast<decltype(a.name)>(Proc("gl" #name)); if(!a.name)return false
        LOAD(GenFramebuffers); LOAD(DeleteFramebuffers); LOAD(BindFramebuffer); LOAD(FramebufferTexture2D); LOAD(CheckFramebufferStatus);
        LOAD(GenRenderbuffers); LOAD(DeleteRenderbuffers); LOAD(BindRenderbuffer); LOAD(RenderbufferStorage); LOAD(FramebufferRenderbuffer);
        LOAD(CreateShader); LOAD(ShaderSource); LOAD(CompileShader); LOAD(GetShaderiv); LOAD(GetShaderInfoLog);
        LOAD(DeleteShader); LOAD(DeleteProgram); LOAD(DeleteBuffers); LOAD(DeleteVertexArrays); LOAD(CreateProgram); LOAD(AttachShader); LOAD(LinkProgram); LOAD(GetProgramiv);
        LOAD(UseProgram); LOAD(GetUniformLocation); LOAD(Uniform1i); LOAD(Uniform1f); LOAD(Uniform2f); LOAD(ActiveTexture); LOAD(ClientActiveTexture);
        LOAD(BindBuffer);LOAD(GenBuffers);LOAD(BufferData);LOAD(GenVertexArrays);LOAD(BindVertexArray);LOAD(BlendEquation);
#undef LOAD
        a.DeleteQueries=reinterpret_cast<decltype(a.DeleteQueries)>(Proc("glDeleteQueries"));
        a.GenQueries=reinterpret_cast<decltype(a.GenQueries)>(Proc("glGenQueries"));
        a.BeginQuery=reinterpret_cast<decltype(a.BeginQuery)>(Proc("glBeginQuery"));
        a.EndQuery=reinterpret_cast<decltype(a.EndQuery)>(Proc("glEndQuery"));
        a.GetQueryiv=reinterpret_cast<decltype(a.GetQueryiv)>(Proc("glGetQueryiv"));
        a.GetQueryObjectiv=reinterpret_cast<decltype(a.GetQueryObjectiv)>(Proc("glGetQueryObjectiv"));
        a.GetQueryObjectui64v=reinterpret_cast<decltype(a.GetQueryObjectui64v)>(Proc("glGetQueryObjectui64v"));
        return true;
    }
    // Saves state in the backend's current context; no context switch or GL finish.
    struct State
    {
        Api& a; GLint program=0,fbo=0,rbo=0,active=0,matrix=0,drawBuffer=0,unpackBuffer=0,bindings[7]={};
        bool restored=false;
        bool queryBegun=false;
        bool queryAttempted=false;
        explicit State(Api& api):a(api)
        {
            glGetIntegerv(0x8B8D,&program); glGetIntegerv(0x8CA6,&fbo);
            glGetIntegerv(0x8CA7,&rbo); glGetIntegerv(0x84E0,&active); glGetIntegerv(GL_MATRIX_MODE,&matrix);
            glGetIntegerv(GL_DRAW_BUFFER,&drawBuffer);
            glGetIntegerv(0x88EF,&unpackBuffer);
            for(int i=0;i<7;++i){a.ActiveTexture(TEX0+i);glGetIntegerv(GL_TEXTURE_BINDING_2D,bindings+i);}
            glPushAttrib(GL_ALL_ATTRIB_BITS); glPushClientAttrib(GL_CLIENT_PIXEL_STORE_BIT);
            glMatrixMode(GL_PROJECTION);glPushMatrix();glMatrixMode(GL_MODELVIEW);glPushMatrix();
        }
        void Restore()
        {
            if(restored)return;restored=true;
            if(queryBegun)a.EndQuery(0x88BF);
            a.BindFramebuffer(FBO,fbo);a.BindRenderbuffer(RBO,rbo);a.UseProgram(program);
            glMatrixMode(GL_MODELVIEW);glPopMatrix();glMatrixMode(GL_PROJECTION);glPopMatrix();
            glMatrixMode(matrix);glPopClientAttrib();glPopAttrib();
            for(int i=0;i<7;++i){a.ActiveTexture(TEX0+i);glBindTexture(GL_TEXTURE_2D,bindings[i]);}
            a.ActiveTexture(active);
            a.BindBuffer(0x88EC,unpackBuffer);
        }
        ~State(){Restore();}
    };
#include "ModelContextLifecycle.inl"
    GLuint Program(Api& a,const char* vertex,const char* fragment)
    {
        GLuint shaders[2]={}; const char* sources[2]={vertex,fragment};
        for(int i=0;i<2;++i)
        {
            shaders[i]=a.CreateShader(i ? FRAGMENT : VERTEX);
            a.ShaderSource(shaders[i],1,sources+i,NULL);a.CompileShader(shaders[i]);
            GLint ok=0;a.GetShaderiv(shaders[i],0x8B81,&ok);
            if(!ok)
            {
                char error[512]={};a.GetShaderInfoLog(shaders[i],sizeof(error)-1,NULL,error);
                Log("shader failure=%s",error);
                for(int j=0;j<=i;++j)a.DeleteShader(shaders[j]);return 0;
            }
        }
        GLuint p=a.CreateProgram();for(int i=0;i<2;++i){a.AttachShader(p,shaders[i]);a.DeleteShader(shaders[i]);}
        a.LinkProgram(p);GLint ok=0;a.GetProgramiv(p,0x8B82,&ok);if(!ok){a.DeleteProgram(p);return 0;}return p;
    }
    void Parameters(GLint filter=GL_NEAREST)
    {
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,filter);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,filter);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,0x812F);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,0x812F);
    }
#include "WorldBaseCache.inl"
#include "SpriteBlendPalette.inl"
    bool Initialize(Renderer& r)
    {
        Api& a=r.api;
        r.context=wglGetCurrentContext();CreateNamespaceCookie(r);
        const char* vertex="#version 120\n varying vec2 uv; varying float row,h; void main(){gl_Position=ftransform();uv=gl_MultiTexCoord0.xy;row=gl_Color.r*31.0;h=gl_MultiTexCoord0.z;}";
        const char* fragment=
            "#version 120\n uniform sampler2D tex,pal,shd; uniform vec2 texSize;"
            "uniform float textured,flatIndex,shadeOn,outputKey,heightBias,textureDetail;varying vec2 uv;varying float row,h;"
            "vec4 lookup(float i){if(shadeOn>0.5)i=floor(texture2D(shd,vec2((i+0.5)/256.0,(clamp(floor(row+0.0001),0.0,31.0)+0.5)/32.0)).r*255.0+0.5);"
            "if(abs(i-outputKey)<0.5)return vec4(0.0);return vec4(texture2D(pal,vec2((i+0.5)/256.0,0.5)).rgb,1.0);}"
            "vec4 tap(vec2 p){float i=floor(texture2D(tex,(p+0.5)/texSize).r*255.0+0.5);return lookup(i);}"
            "void main(){vec4 c;if(textured>0.5){vec2 p=uv*texSize-0.5,b=floor(p),f=fract(p);"
            "c=mix(mix(tap(b),tap(b+vec2(1,0)),f.x),mix(tap(b+vec2(0,1)),tap(b+vec2(1,1)),f.x),f.y);c=mix(c,tap(floor(p+0.5)),textureDetail);}else c=lookup(flatIndex);"
            "gl_FragDepth=1.0-mod(floor(h)+heightBias,256.0)/255.0;gl_FragColor=c;}";
        r.program=Program(a,vertex,fragment);
        const char* cv="#version 120\n varying vec2 uv;void main(){gl_Position=ftransform();uv=gl_MultiTexCoord0.xy;}";
        const char* cf="#version 120\n uniform sampler2D image,ownership,stockReference;uniform float masked,hasReference,stockSurfaces,detail,sharpen,highResolution,opacity,travelClip;uniform vec2 size,sourceScale,imageScale,imageOffset,maskDimensions,maskOffset,maskExtent;varying vec2 uv;"
            "vec4 ref(vec2 p){return texture2D(stockReference,p);}void main(){"
            "vec2 pixel=fwidth(uv),own=maskOffset+uv*maskExtent;if(travelClip>.5 && (any(lessThan(own,vec2(0))) || any(greaterThanEqual(own,maskDimensions))))discard;if(masked>0.5 && texture2D(ownership,(floor(own+0.0001)+.5)*sourceScale/maskDimensions).r<0.5)discard;vec4 c=vec4(0);"
            "if(highResolution>0.5){vec2 ratio=pixel*size;vec2 spread=clamp((ratio-1.0)*.5,vec2(0),ratio*.25)/max(size,vec2(1));for(int y=0;y<2;++y)for(int x=0;x<2;++x)c+=texture2D(image,imageOffset+(uv+(vec2(float(x),float(y))*2.0-1.0)*spread)*imageScale);c*=.25;}"
            "else {for(int y=0;y<4;++y)for(int x=0;x<4;++x)c+=texture2D(image,uv+(vec2(float(x),float(y))-1.5)/size);c/=16.0;}"
            "if(hasReference>0.5){vec4 s=ref(uv);if(s.a>0.5){if(c.a<0.0625)c=s;"
            "if(stockSurfaces>0.5){c.rgb=s.rgb*c.a;if(detail<1.0 || sharpen>0.0){vec3 neighbours=vec3(0);float n=0.0;"
            "for(int k=0;k<4;++k){vec2 d=k==0?vec2(1,0):k==1?vec2(-1,0):k==2?vec2(0,1):vec2(0,-1);vec4 t=ref(uv+d*4.0/size);"
            "if(t.a>0.5){neighbours+=t.rgb;n+=1.0;}}"
            "vec3 soft=(4.0*s.rgb+neighbours)/(4.0+n),average=(s.rgb+neighbours)/(1.0+n);"
            "c.rgb=clamp(mix(soft,s.rgb,detail)+sharpen*(s.rgb-average),0.0,1.0)*c.a;}}}"
            "else {if(c.a>0.999)c=vec4(0);else {float adjacent=0.0;for(int y=-1;y<=1;++y)for(int x=-1;x<=1;++x)"
            "adjacent=max(adjacent,texture2D(stockReference,uv+vec2(float(x),float(y))*4.0/size).a);if(adjacent<0.5)c=vec4(0);}}}gl_FragColor=c*opacity;}";
        r.composite=Program(a,cv,cf);if(!r.program || !r.composite)return false;
        // Resolve ownership texel-boundary ties consistently for full and cropped
        // quads. A tiny source-texel bias avoids scale-dependent float rounding.
        const char* sprite="#version 120\n uniform sampler2D image,pal,ownership;uniform vec2 size;uniform float key,opacity;uniform int lighting,masked;varying vec2 uv;"
            "vec4 tap(vec2 p){float index=floor(texture2D(image,(p+.5)/size).r*255.0+.5);if(abs(index-key)<.5)return vec4(0);if(lighting==1)return vec4(vec3((index-79.0)/30.0),1);vec4 c=texture2D(pal,vec2((index+.5)/256.0,.5));return lighting==2?vec4(c.rgb*c.a,c.a):vec4(c.rgb,1);}"
            "void main(){if(masked!=0 && texture2D(ownership,(floor(uv*size+0.0001)+.5)/size).r<.5)discard;vec2 p=uv*size-.5,b=floor(p),f=fract(p);"
            "vec4 c=mix(mix(tap(b),tap(b+vec2(1,0)),f.x),mix(tap(b+vec2(0,1)),tap(b+vec2(1,1)),f.x),f.y);if(c.a<=0.0)discard;gl_FragColor=c*opacity;}";
        r.spriteProgram=Program(a,cv,sprite);if(!r.spriteProgram)return false;glGenTextures(1,&r.spriteMask);
        if(a.MultiTexCoord4f)
        {
            const char* av="#version 120\n varying vec2 uv;varying vec4 spec,region,maskInfo,tint,maskMap;void main(){gl_Position=ftransform();uv=gl_MultiTexCoord0.xy;spec=gl_MultiTexCoord1;region=gl_MultiTexCoord2;maskInfo=gl_MultiTexCoord3;tint=gl_Color;maskMap=gl_MultiTexCoord4;}";
            const char* af="#version 120\n uniform sampler2D image,pal,ownership,rgba0,rgba1,rgba2,rgba3;uniform vec2 atlasSize,maskSize,pageSize0,pageSize1,pageSize2,pageSize3;uniform int lighting;uniform float maskPacking;varying vec2 uv;varying vec4 spec,region,maskInfo,tint,maskMap;"
                "float owned(vec2 p){vec2 t=vec2(floor(p.x/maskPacking),p.y);float v=floor(texture2D(ownership,(t+.5)/maskSize).r*255.0+.5);return maskPacking>1.5?mod(floor(v/exp2(mod(p.x,8.0))+.0001),2.0):v/255.0;}"
                "vec4 tap(vec2 p){p=clamp(p,vec2(0),spec.xy-1.0);float index=floor(texture2D(image,(region.xy+p+.5)/atlasSize).r*255.0+.5);"
                "if(abs(index-spec.z)<.5)return vec4(0);if(lighting==1)return vec4(vec3((index-79.0)/30.0),1);vec4 c=texture2D(pal,vec2((index+.5)/256.0,.5));return spec.w<0.0?vec4(c.rgb*c.a,c.a):vec4(c.rgb,1);}"
                "vec4 modelTap(vec2 p){p=clamp(region.xy+p*spec.xy,region.xy-vec2(.5),region.xy+spec.xy+vec2(.5));if(maskInfo.w<1.5)return texture2D(rgba0,p/pageSize0);if(maskInfo.w<2.5)return texture2D(rgba1,p/pageSize1);if(maskInfo.w<3.5)return texture2D(rgba2,p/pageSize2);return texture2D(rgba3,p/pageSize3);}"
                "void main(){vec2 pixel=fwidth(uv);vec2 lineP=region.xy+uv*region.zw,lineV=spec.zw-spec.xy;float lineT=clamp(dot(lineP-spec.xy,lineV)/max(dot(lineV,lineV),.0001),0.0,1.0);float lineD=length(lineP-spec.xy-lineV*lineT);vec2 lineN=(lineP-spec.xy-lineV*lineT)/max(lineD,.0001);float lineW=max(dot(abs(lineN),fwidth(lineP)),.001);if(maskInfo.z>.5 && owned(maskInfo.xy+clamp(floor(maskMap.xy+uv*maskMap.zw+0.0001),vec2(0),region.zw-1.0))<.5)discard;"
                "if(maskInfo.w>.5){vec2 own=maskMap.xy+uv*maskMap.zw;if(any(lessThan(own,vec2(0))) || any(greaterThanEqual(own,region.zw)))discard;}"
                "if(maskInfo.w<-.5){float a=maskInfo.w> -1.5?1.0-smoothstep(.5-lineW*.5,.5+lineW*.5,lineD):1.0-step(.501,lineD);gl_FragColor=vec4(tint.rgb*a,a);return;}"
                "vec4 c=vec4(0);if(maskInfo.w>.5){vec2 ratio=pixel*spec.xy;vec2 spread=clamp((ratio-1.0)*.5,vec2(0),ratio*.25)/max(spec.xy,vec2(1));for(int y=0;y<2;++y)for(int x=0;x<2;++x)c+=modelTap(uv+(vec2(float(x),float(y))*2.0-1.0)*spread);c*=.25;}"
                "else {vec2 p=uv*spec.xy-.5,b=floor(p),f=fract(p);c=mix(mix(tap(b),tap(b+vec2(1,0)),f.x),mix(tap(b+vec2(0,1)),tap(b+vec2(1,1)),f.x),f.y);}"
                "if(c.a<=0.0)discard;gl_FragColor=c*abs(spec.w);}";
            r.atlasProgram=Program(a,av,af);
            if(r.atlasProgram)
            {
                a.UseProgram(r.atlasProgram);a.Uniform1i(a.GetUniformLocation(r.atlasProgram,"image"),0);a.Uniform1i(a.GetUniformLocation(r.atlasProgram,"pal"),1);a.Uniform1i(a.GetUniformLocation(r.atlasProgram,"ownership"),2);
                const char* images[]={"rgba0","rgba1","rgba2","rgba3"};const char* sizes[]={"pageSize0","pageSize1","pageSize2","pageSize3"};
                for(unsigned i=0;i<4;++i){a.Uniform1i(a.GetUniformLocation(r.atlasProgram,images[i]),3+i);r.atlasPageSize[i]=a.GetUniformLocation(r.atlasProgram,sizes[i]);}
                r.atlasMaskSize=a.GetUniformLocation(r.atlasProgram,"maskSize");r.atlasMaskPacking=a.GetUniformLocation(r.atlasProgram,"maskPacking");r.atlasSize=a.GetUniformLocation(r.atlasProgram,"atlasSize");r.atlasLighting=a.GetUniformLocation(r.atlasProgram,"lighting");
            }
        }
        a.UseProgram(r.spriteProgram);a.Uniform1i(a.GetUniformLocation(r.spriteProgram,"image"),0);a.Uniform1i(a.GetUniformLocation(r.spriteProgram,"pal"),1);a.Uniform1i(a.GetUniformLocation(r.spriteProgram,"ownership"),2);
        r.spriteSize=a.GetUniformLocation(r.spriteProgram,"size");r.spriteKey=a.GetUniformLocation(r.spriteProgram,"key");r.spriteOpacity=a.GetUniformLocation(r.spriteProgram,"opacity");r.spriteLighting=a.GetUniformLocation(r.spriteProgram,"lighting");r.spriteMasked=a.GetUniformLocation(r.spriteProgram,"masked");
        const char* indexed="#version 120\n uniform sampler2D image,pal,ownership;uniform float masked;varying vec2 uv;void main(){"
            "if(masked>0.5 && texture2D(ownership,uv).r<0.5)discard;float i=floor(texture2D(image,uv).r*255.0+0.5);"
            "gl_FragColor=vec4(texture2D(pal,vec2((i+0.5)/256.0,0.5)).rgb,1.0);}";
        r.indexProgram=Program(a,cv,indexed);
        // Built-in scaling filters matching ScaleBase.comp (0=Catmull-Rom,
        // 1=Nearest, 2=Sharp Linear, 3=Lanczos2, 4=Dedither, 5=Bilinear).
        const char* scale="#version 120\n uniform sampler2D image;uniform vec2 size,outputSize;uniform int filterMode;varying vec2 uv;"
            "float jincW(float x,float wa,float wb){return x<1e-5?wa*wb:sin(x*wa)*sin(x*wb)/(x*x);}"
            "vec3 jinc2(vec2 p,float ws,float sc){float pi=3.14159265358979323846,wa=ws*pi,wb=sc*pi;vec2 tc=floor(p-0.5)+0.5;"
            "vec3 sum=vec3(0.0),mn=vec3(1.0),mx=vec3(0.0);float wsum=0.0;"
            "for(int iy=-1;iy<=2;++iy)for(int ix=-1;ix<=2;++ix){vec2 pos=tc+vec2(float(ix),float(iy));float w=jincW(length(p-pos),wa,wb);"
            "vec3 c=texture2D(image,pos/size).rgb;sum+=c*w;wsum+=w;if(ix>=0 && ix<=1 && iy>=0 && iy<=1){mn=min(mn,c);mx=max(mx,c);}}"
            "vec3 r=sum/wsum;return mix(r,clamp(r,mn,mx),0.8);}"
            "void main(){vec2 p=uv*size;vec3 col;"
            "if(filterMode==1){vec2 src=(clamp(floor(p),vec2(0.0),size-1.0)+0.5)/size;col=texture2D(image,src).rgb;}"
            "else if(filterMode==2){vec2 sc=max(outputSize/max(size,vec2(1.0)),vec2(1.0));vec2 rr=0.5-0.5/sc;vec2 cd=fract(p)-0.5;vec2 f=(cd-clamp(cd,-rr,rr))*sc+0.5;col=texture2D(image,(floor(p)+f)/size).rgb;}"
            "else if(filterMode==3){col=jinc2(p,0.5,1.0);}"
            "else if(filterMode==4){col=jinc2(p,0.377,0.82);}"
            "else if(filterMode==5){col=texture2D(image,uv).rgb;}"
            "else{vec2 b=floor(p-0.5)+0.5,f=p-b;"
            "vec2 w0=f*(-0.5+f*(1.0-0.5*f)),w1=1.0+f*f*(-2.5+1.5*f),w2=f*(0.5+f*(2.0-1.5*f)),w3=f*f*(-0.5+0.5*f);"
            "vec2 w12=w1+w2,p0=(b-1.0)/size,p1=(b+w2/w12)/size,p2=(b+2.0)/size;"
            "vec4 c=texture2D(image,vec2(p0.x,p0.y))*w0.x*w0.y+texture2D(image,vec2(p1.x,p0.y))*w12.x*w0.y+texture2D(image,vec2(p2.x,p0.y))*w3.x*w0.y;"
            "c+=texture2D(image,vec2(p0.x,p1.y))*w0.x*w12.y+texture2D(image,vec2(p1.x,p1.y))*w12.x*w12.y+texture2D(image,vec2(p2.x,p1.y))*w3.x*w12.y;"
            "c+=texture2D(image,vec2(p0.x,p2.y))*w0.x*w3.y+texture2D(image,vec2(p1.x,p2.y))*w12.x*w3.y+texture2D(image,vec2(p2.x,p2.y))*w3.x*w3.y;col=c.rgb;}"
            "gl_FragColor=vec4(col,1.0);}";
        r.scaleProgram=Program(a,cv,scale);
        const char* nv="#version 120\n varying vec2 uv;varying vec4 tint;void main(){gl_Position=ftransform();uv=gl_MultiTexCoord0.xy;tint=gl_Color;}";
        const char* nf="#version 120\n varying vec2 uv;varying vec4 tint;void main(){float bits=floor(tint.a*15.0+0.5);float bit=(uv.x<.5?0.0:1.0)+(uv.y<.5?0.0:2.0);if(mod(floor(bits/exp2(bit)),2.0)<.5)discard;float d=length(uv*2.0-1.0);float aa=max(fwidth(d),.001);float alpha=1.0-smoothstep(1.0-aa,1.0+aa,d);gl_FragColor=vec4(tint.rgb*alpha,alpha);}";
        r.nanoProgram=Program(a,nv,nf);if(!r.indexProgram || !r.scaleProgram || !r.nanoProgram)return false;
        const char* lf="#version 120\n uniform sampler2D ownership;uniform vec2 size,origin,start,finish;uniform int masked,aa;varying vec2 uv;varying vec4 tint;"
            "void main(){vec2 p=origin+uv*size,v=finish-start;float t=clamp(dot(p-start,v)/max(dot(v,v),.0001),0.0,1.0);float d=length(p-start-v*t);vec2 n=(p-start-v*t)/max(d,.0001);float w=max(dot(abs(n),fwidth(p)),.001);if(masked!=0 && texture2D(ownership,(floor(uv*size+0.0001)+.5)/size).r<.5)discard;float a=aa!=0?1.0-smoothstep(.5-w*.5,.5+w*.5,d):1.0-step(.501,d);gl_FragColor=vec4(tint.rgb*a,a);}";
        r.lineProgram=Program(a,nv,lf);if(!r.lineProgram)return false;
        a.UseProgram(r.program);a.Uniform1i(a.GetUniformLocation(r.program,"tex"),0);
        a.Uniform1i(a.GetUniformLocation(r.program,"pal"),1);a.Uniform1i(a.GetUniformLocation(r.program,"shd"),2);
        a.UseProgram(r.composite);a.Uniform1i(a.GetUniformLocation(r.composite,"image"),0);
        a.Uniform1i(a.GetUniformLocation(r.composite,"ownership"),2);
        a.Uniform1i(a.GetUniformLocation(r.composite,"stockReference"),1);
        a.UseProgram(r.indexProgram);a.Uniform1i(a.GetUniformLocation(r.indexProgram,"image"),0);
        a.Uniform1i(a.GetUniformLocation(r.indexProgram,"pal"),1);a.Uniform1i(a.GetUniformLocation(r.indexProgram,"ownership"),2);
        a.UseProgram(r.scaleProgram);a.Uniform1i(a.GetUniformLocation(r.scaleProgram,"image"),0);
        a.GenFramebuffers(1,&r.fbo);a.GenRenderbuffers(1,&r.depth);
        a.GenFramebuffers(1,&r.worldFbo);
        glGenTextures(1,&r.color);glGenTextures(1,&r.palette);glGenTextures(1,&r.shade);glGenTextures(1,&r.reference);
        glGenTextures(1,&r.worldColor);glGenTextures(1,&r.worldIndices);glGenTextures(1,&r.background);glGenTextures(1,&r.mask);
        r.context=wglGetCurrentContext();r.ready=true;
        if(a.DeleteQueries && a.GenQueries && a.BeginQuery && a.EndQuery && a.GetQueryiv && a.GetQueryObjectiv && a.GetQueryObjectui64v)a.GenQueries(2,r.queries);
        Log("PRESENT backendContext=%p thread=%lu vendor=%s renderer=%s version=%s",r.context,GetCurrentThreadId(),glGetString(GL_VENDOR),glGetString(GL_RENDERER),glGetString(GL_VERSION));
        return true;
    }
    bool Valid(const HardwareFrameBridge::Unit& u,unsigned depth=0)
    {
        if(!std::isfinite(u.opacity) || u.opacity<=0 || u.opacity>1 || (u.opacity<1 && (!u.blend || u.blend->size()!=65536)))return false;
        if(depth>=16 || u.attached.size()>32)return false;
        if(u.rasterScale!=1 && u.rasterScale!=2 && u.rasterScale!=4)return false;
        unsigned sy=u.rasterScaleY?u.rasterScaleY:u.rasterScale;if(sy!=u.rasterScale && sy*2!=u.rasterScale)return false;
        if(u.skinned)return u.width && u.height && u.width<=2048 && u.height<=2048 && u.stockRGBA.empty() && !u.stockSurfaces && GpuModels::Valid(*u.skinned) &&
            std::all_of(u.attached.begin(),u.attached.end(),[&](const HardwareFrameBridge::Unit::Attached& child){return child.unit && std::isfinite(child.offset.x) && std::isfinite(child.offset.y) && std::isfinite(child.offset.z) && Valid(*child.unit,depth+1);});
#ifndef TADR_MODEL_TEST
        return false; // CPU-posed legacy packets exist only in regression tests.
#else
        if(!u.width || !u.height || u.width>512 || u.height>512 || u.triangles.empty() || u.triangles.size()>16384 || u.textures.size()>1024)return false;
        if(u.shade && u.shade->size()!=8192)return false;
        if(!u.stockRGBA.empty() && u.stockRGBA.size()!=static_cast<size_t>(u.width)*u.height*4)return false;
        if(!std::isfinite(u.textureDetail) || u.textureDetail<0 || u.textureDetail>1)return false;
        if(!std::isfinite(u.sharpen) || u.sharpen<0 || u.sharpen>2)return false;
        size_t bytes=0;
        for(const auto& t:u.textures)
        {if(!t.width || !t.height || t.width>2048 || t.height>2048 || t.pixels.size()!=t.width*t.height)return false;bytes+=t.pixels.size();}
        if(bytes>16*1024*1024)return false;
        for(const auto& t:u.triangles)if(t.texture<-1 || t.texture>=static_cast<int>(u.textures.size()))return false;
        for(const auto& t:u.triangles)for(const auto& v:t.vertices)
            if(!std::isfinite(v.x) || !std::isfinite(v.y) || !std::isfinite(v.z) || !std::isfinite(v.u) || !std::isfinite(v.v) || !std::isfinite(v.shade))return false;
        return true;
#endif
    }
    bool Equal(const HardwareFrameBridge::Unit& a,const HardwareFrameBridge::Unit& b)
    {
        if(a.attached.size()!=b.attached.size())return false;
        for(size_t n=0;n<a.attached.size();++n)
        {
            const auto& x=a.attached[n];const auto& y=b.attached[n];
            if(x.offset.x!=y.offset.x || x.offset.y!=y.offset.y || x.offset.z!=y.offset.z || !Equal(*x.unit,*y.unit))return false;
        }
        if(a.skinned || b.skinned)return a.skinned==b.skinned && a.width==b.width && a.height==b.height && a.hotX==b.hotX && a.hotY==b.hotY &&
            a.sourceWidth==b.sourceWidth && a.sourceHeight==b.sourceHeight && a.sourceHotX==b.sourceHotX && a.sourceHotY==b.sourceHotY &&
            a.rasterScale==b.rasterScale && a.rasterScaleY==b.rasterScaleY && a.key==b.key && a.heightBias==b.heightBias && a.hasHeight==b.hasHeight && a.opacity==b.opacity && a.blend==b.blend &&
            !memcmp(a.palette,b.palette,sizeof(a.palette)) && (a.shade==b.shade || a.Shade()==b.Shade());
        if(a.width!=b.width || a.height!=b.height || a.hotX!=b.hotX || a.hotY!=b.hotY || a.key!=b.key || a.heightBias!=b.heightBias || a.hasHeight!=b.hasHeight ||
            a.textureDetail!=b.textureDetail || a.sharpen!=b.sharpen || a.stockSurfaces!=b.stockSurfaces || a.stockRGBA!=b.stockRGBA || memcmp(a.palette,b.palette,sizeof(a.palette)) || (a.shade!=b.shade && a.Shade()!=b.Shade()) || a.textures.size()!=b.textures.size() || a.triangles.size()!=b.triangles.size())return false;
        for(unsigned i=0;i<a.textures.size();++i)
        {const auto& x=a.textures[i];const auto& y=b.textures[i];if(x.width!=y.width || x.height!=y.height || x.key!=y.key || x.pixels!=y.pixels)return false;}
        for(unsigned i=0;i<a.triangles.size();++i)
        {
            const auto& x=a.triangles[i];const auto& y=b.triangles[i];
            if(x.texture!=y.texture || x.index!=y.index || x.shaded!=y.shaded)return false;
            for(int v=0;v<3;++v)if(memcmp(&x.vertices[v],&y.vertices[v],sizeof(HardwareFrameBridge::Vertex)))return false;
        }
        return true;
    }
    bool DrawModels(const HardwareFrameBridge::Unit& u,unsigned width,unsigned height,int hotX,int hotY,UnitPose::Vec3 origin={},unsigned depth=0,unsigned scale=4,unsigned scaleY=0,const GpuModels::Instance* rootInst=nullptr)
    {
        if(depth>=16 || !u.skinned)return false;
        float drawHotX=static_cast<float>(hotX),drawHotY=static_cast<float>(hotY);
        if(depth>0 && rootInst)
        {
            LARGE_INTEGER now,freq;QueryPerformanceCounter(&now);QueryPerformanceFrequency(&freq);
            const auto delta=GpuModels::ChildMotionDelta(rootInst,*u.skinned,origin,now.QuadPart,freq.QuadPart,GpuModels::LocalTiles());
            drawHotX+=delta.x;drawHotY+=delta.y;
        }
        if(!GpuModels::Draw(*u.skinned,width,height,drawHotX,drawHotY,u.key,u.heightBias,u.palette,u.Shade(),origin,static_cast<float>(scale),static_cast<float>(scaleY?scaleY:scale),depth>0))return false;
        const GpuModels::Instance* nextRoot=(depth==0)?u.skinned.get():rootInst;
        for(const auto& child:u.attached)
        {
            UnitPose::Vec3 offset={origin.x+child.offset.x,origin.y+child.offset.y,origin.z+child.offset.z};
            if(!child.unit || !DrawModels(*child.unit,width,height,hotX,hotY,offset,depth+1,scale,scaleY,nextRoot))return false;
        }
        return true;
    }
    bool ModelTileStamp(const HardwareFrameBridge::Unit& root,const Renderer::EffectTile& tile,Renderer::TileStamp& stamp)
    {
#ifdef TADR_MODEL_TEST
        if(g_testTileStampFailure)throw std::bad_alloc();
#endif
        stamp.tile=tile;
        if(!root.skinned)return false;
        stamp.bytes.reserve(2048+(root.skinned->lit?root.Shade().size():0)+root.skinned->current.pieces.size()*(sizeof(UnitPose::Matrix)+1));stamp.meshes.reserve(1);
        auto append=[&](const void* data,size_t size){if(!size)return;const BYTE* p=static_cast<const BYTE*>(data);stamp.bytes.insert(stamp.bytes.end(),p,p+size);};
        auto put=[&](const auto& value){append(&value,sizeof(value));};
        put(tile.width);put(tile.height);put(tile.scale);put(tile.scaleY);int hotX=root.hotX-tile.crop.left,hotY=root.hotY-tile.crop.top;put(hotX);put(hotY);bool crisp=ModelOptions::Crisp();put(crisp);
        LARGE_INTEGER stampNow={},stampFreq={};
        if(!root.attached.empty()){QueryPerformanceCounter(&stampNow);QueryPerformanceFrequency(&stampFreq);}
        auto collect=[&](auto&& self,const HardwareFrameBridge::Unit& u,UnitPose::Vec3 origin,unsigned depth)->bool
        {
            if(depth>=16 || !u.skinned || stamp.bytes.size()>256*1024)return false;
            put(origin);put(u.key);put(u.heightBias);append(u.palette,sizeof(u.palette));
            if(depth>0)
            {
                const auto delta=GpuModels::ChildMotionDelta(root.skinned.get(),*u.skinned,origin,stampNow.QuadPart,stampFreq.QuadPart,GpuModels::LocalTiles());
                put(delta);
            }
            const auto& shade=u.Shade();size_t count=u.skinned->lit?shade.size():0;put(count);append(shade.data(),count);
            if(!GpuModels::RenderStamp(*u.skinned,stamp.bytes))return false;
            stamp.meshes.push_back(u.skinned->mesh);count=u.attached.size();put(count);
            for(const auto& child:u.attached){auto offset=origin;offset.x+=child.offset.x;offset.y+=child.offset.y;offset.z+=child.offset.z;if(!child.unit || !self(self,*child.unit,offset,depth+1))return false;}return true;
        };
        bool good=collect(collect,root,{},0);stamp.ownedBytes+=stamp.bytes.capacity()+stamp.meshes.capacity()*sizeof(std::weak_ptr<const GpuModels::Mesh>);
        return good && stamp.bytes.size()<=256*1024;
    }
    bool SameModelInputs(const Renderer::TileStamp& old,const Renderer::TileStamp& now)
    {
        if(old.bytes.empty() || old.bytes!=now.bytes || old.meshes.size()!=now.meshes.size())return false;
        for(size_t i=0;i<old.meshes.size();++i){auto a=old.meshes[i].lock(),b=now.meshes[i].lock();if(!a || !b || a!=b)return false;}
        return true;
    }
    bool RenderUnit(Renderer& r,const HardwareFrameBridge::Unit& u)
    {
        Api& a=r.api;unsigned scale=u.rasterScale,scaleY=u.rasterScaleY?u.rasterScaleY:scale,allocationWidth=u.width,allocationHeight=u.height;
        if(r.scratchTarget)
        {
            allocationWidth=(std::max)(r.width,16u);allocationHeight=(std::max)(r.height,16u);
            if(ModernEffectCapture() && (u.width>512 || u.height>512)){allocationWidth=(std::max)(r.width,(u.width+63)&~63u);allocationHeight=(std::max)(r.height,(u.height+63)&~63u);}
            else {while(allocationWidth<u.width)allocationWidth*=2;while(allocationHeight<u.height)allocationHeight*=2;}
        }
        if(!r.maxTextureSize)glGetIntegerv(GL_MAX_TEXTURE_SIZE,&r.maxTextureSize);
        unsigned budgetWidth=16,budgetHeight=16;while(budgetWidth<allocationWidth)budgetWidth*=2;while(budgetHeight<allocationHeight)budgetHeight*=2;
        while((scale>1 || scaleY>1) && (budgetWidth*scale>static_cast<unsigned>(r.maxTextureSize) || budgetHeight*scaleY>static_cast<unsigned>(r.maxTextureSize) ||
            static_cast<size_t>(budgetWidth)*budgetHeight*scale*scaleY*8>128*1024*1024))
        {if(scale>scaleY)scale/=2;else scaleY/=2;}
        int width=u.width*scale,height=u.height*scaleY;
        a.BindBuffer(0x88EC,0);
        a.ActiveTexture(TEX0);a.BindFramebuffer(FBO,r.fbo);
        if(r.scale!=scale || r.scaleY!=scaleY || r.width!=allocationWidth || r.height!=allocationHeight)
        {
            LARGE_INTEGER allocationStart;QueryPerformanceCounter(&allocationStart);
            if(r.scratchTarget)
            {
                ++r.scratchAllocations;
                Log("SCRATCH capacity=%ux%u allocations=%u nominalTargetKiB=%u scale=%ux%u",allocationWidth,allocationHeight,r.scratchAllocations,static_cast<unsigned>(static_cast<size_t>(allocationWidth)*allocationHeight*(scale*scaleY*8+2)/1024),scale,scaleY);
            }
            glBindTexture(GL_TEXTURE_2D,r.color);Parameters(GL_LINEAR);
            glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,allocationWidth*scale,allocationHeight*scaleY,0,GL_RGBA,GL_UNSIGNED_BYTE,NULL);
            a.FramebufferTexture2D(FBO,COLOR,GL_TEXTURE_2D,r.color,0);a.BindRenderbuffer(RBO,r.depth);
            a.RenderbufferStorage(RBO,0x81A6,allocationWidth*scale,allocationHeight*scaleY);a.FramebufferRenderbuffer(FBO,DEPTH,RBO,r.depth);
            r.width=allocationWidth;r.height=allocationHeight;r.scale=scale;r.scaleY=scaleY;r.scratchAllocationMs+=Since(allocationStart);
        }
        glDrawBuffer(COLOR);if(a.CheckFramebufferStatus(FBO)!=0x8CD5)return false;
        glDisable(GL_SCISSOR_TEST);glDisable(GL_CULL_FACE);glDisable(GL_BLEND);glDisable(GL_ALPHA_TEST);glDisable(GL_STENCIL_TEST);
        glDisable(GL_COLOR_LOGIC_OP);glDisable(GL_DITHER);glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
        // A flat CPU cache omits its height plane after construction/static
        // caching. Native geometry still needs full 3D depth for doors/overlap.
        if(u.skinned || u.hasHeight)glEnable(GL_DEPTH_TEST);else glDisable(GL_DEPTH_TEST);
        glDepthFunc(GL_LEQUAL);glDepthMask(GL_TRUE);glDepthRange(0,1);
        glViewport(0,0,width,height);glClearColor(0,0,0,0);glClearDepth(1);
        bool clippedClear=false; // Driver fast-clear is faster in the matched benchmark.
#ifdef TADR_MODEL_TEST
        clippedClear=r.scratchTarget && g_testClippedClear;
#endif
        if(clippedClear){glEnable(GL_SCISSOR_TEST);glScissor(0,0,(std::min)(static_cast<int>(r.width*scale),width+2),(std::min)(static_cast<int>(r.height*scaleY),height+2));}
        glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);glDisable(GL_SCISSOR_TEST);
        glMatrixMode(GL_PROJECTION);glLoadIdentity();glOrtho(0,u.width,0,u.height,-8192,8192);glMatrixMode(GL_MODELVIEW);glLoadIdentity();
        glPixelStorei(GL_UNPACK_ALIGNMENT,1);glPixelStorei(GL_UNPACK_ROW_LENGTH,0);glPixelStorei(GL_UNPACK_SKIP_ROWS,0);glPixelStorei(GL_UNPACK_SKIP_PIXELS,0);
        if(u.skinned)
        {
            bool good=DrawModels(u,u.width,u.height,u.hotX,u.hotY,{},0,scale,scaleY);
            GpuModels::FinishBatchDraw();
            ++r.unitRenders;return good;
        }
        if(!u.stockRGBA.empty())
        {a.ActiveTexture(TEX0);glBindTexture(GL_TEXTURE_2D,r.reference);Parameters();glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,u.width,u.height,0,GL_RGBA,GL_UNSIGNED_BYTE,u.stockRGBA.data());}
        UploadBasePalette(r,u.palette);
        a.ActiveTexture(TEX0+2);glBindTexture(GL_TEXTURE_2D,r.shade);Parameters();
        if(u.shade)glTexImage2D(GL_TEXTURE_2D,0,GL_LUMINANCE8,256,32,0,GL_LUMINANCE,GL_UNSIGNED_BYTE,u.shade->data());
        a.ActiveTexture(TEX0);a.UseProgram(r.program);
        a.Uniform1f(a.GetUniformLocation(r.program,"outputKey"),u.key);a.Uniform1f(a.GetUniformLocation(r.program,"heightBias"),u.heightBias);
        a.Uniform1f(a.GetUniformLocation(r.program,"textureDetail"),u.textureDetail);
        // Content-keyed materials share uploads across different unit instances.
        // Hash collisions are checked against dimensions and every source byte.
        if(r.materialBytes>64*1024*1024)
        {
            for(auto& bucket:r.materials)for(auto& uploaded:bucket.second)glDeleteTextures(1,&uploaded.name);
            r.materials.clear();r.materialBytes=0;
        }
        std::vector<GLuint> materialNames(u.textures.size());
        for(unsigned i=0;i<u.textures.size();++i)
        {
            const auto& t=u.textures[i];unsigned long long hash=1469598103934665603ull;
            for(BYTE b:t.pixels){hash^=b;hash*=1099511628211ull;}hash^=static_cast<unsigned long long>(t.width)<<32|t.height;
            auto& bucket=r.materials[hash];
            auto found=std::find_if(bucket.begin(),bucket.end(),[&](const Renderer::Uploaded& value){return value.width==t.width && value.height==t.height && value.pixels==t.pixels;});
            if(found!=bucket.end()){materialNames[i]=found->name;continue;}
            Renderer::Uploaded uploaded;glGenTextures(1,&uploaded.name);
            glBindTexture(GL_TEXTURE_2D,uploaded.name);Parameters();glTexImage2D(GL_TEXTURE_2D,0,GL_LUMINANCE8,t.width,t.height,0,GL_LUMINANCE,GL_UNSIGNED_BYTE,t.pixels.data());
            uploaded.width=t.width;uploaded.height=t.height;uploaded.pixels=t.pixels;
            materialNames[i]=uploaded.name;r.materialBytes+=t.pixels.size();++r.textureUploads;bucket.push_back(std::move(uploaded));
        }
        bool batch=false;int previous=-2;BYTE index=0;bool shaded=false;
        for(const auto& t:u.triangles)
        {
            bool shade=t.shaded && u.shade!=nullptr;
            if(!batch || previous!=t.texture || index!=t.index || shaded!=shade)
            {
                if(batch)glEnd();a.Uniform1f(a.GetUniformLocation(r.program,"textured"),t.texture>=0 ? 1.0f : 0.0f);
                a.Uniform1f(a.GetUniformLocation(r.program,"flatIndex"),t.index);a.Uniform1f(a.GetUniformLocation(r.program,"shadeOn"),shade ? 1.0f : 0.0f);
                if(t.texture>=0){const auto& tex=u.textures[t.texture];glBindTexture(GL_TEXTURE_2D,materialNames[t.texture]);a.Uniform2f(a.GetUniformLocation(r.program,"texSize"),static_cast<float>(tex.width),static_cast<float>(tex.height));}
                glBegin(GL_TRIANGLES);batch=true;previous=t.texture;index=t.index;shaded=shade;
            }
            for(const auto& v:t.vertices)
            {glColor4f(v.shade/31.0f,0,0,1);glTexCoord3f(v.u,v.v,v.y);glVertex3f(v.x+u.hotX,-v.z-v.y*.5f+u.hotY,2*v.y-v.z);}
        }
        if(batch)glEnd();++r.unitRenders;return glGetError()==GL_NO_ERROR;
    }
    void Quad(float x,float y,float w,float h,bool flip=false)
    {
        float bottom=flip ? 1.0f : 0.0f,top=1-bottom;
        glBegin(GL_QUADS);glTexCoord2f(0,bottom);glVertex2f(x,y);glTexCoord2f(1,bottom);glVertex2f(x+w,y);
        glTexCoord2f(1,top);glVertex2f(x+w,y+h);glTexCoord2f(0,top);glVertex2f(x,y+h);glEnd();
    }
    UnitPose::Vec3 ComposedMotion(const Renderer& r,const GpuModels::Instance& instance,unsigned width,unsigned height,unsigned outputWidth,unsigned outputHeight)
    {
        auto value=GpuModels::ViewOffset(instance);
        if(r.localTravel && instance.motion)value=VisualMotion::OnDisplayGrid(*instance.motion,value,static_cast<float>(outputWidth)/width,static_cast<float>(outputHeight)/height,instance.shadow,r.motionCopyX,r.motionCopyY);
        return value;
    }
    UnitPose::Vec3 ComposedLineMotion(const Renderer& r,const Layer& layer,unsigned width,unsigned height,unsigned outputWidth,unsigned outputHeight)
    {
        UnitPose::Vec3 value={};
        const auto* motion=layer.lineMotion?layer.lineMotion.get():(layer.unit && layer.unit->skinned?layer.unit->skinned->motion.get():nullptr);
        if(r.localTravel && motion)value=VisualMotion::OnDisplayGrid(*motion,value,static_cast<float>(outputWidth)/width,static_cast<float>(outputHeight)/height,false,r.motionCopyX,r.motionCopyY);
        return value;
    }
    const BYTE* MaskUpload(Renderer& r,const OwnershipMask& mask,unsigned width,unsigned height)
    {
        if(!mask.Compact() && !mask.Packed())return mask.data();
        r.maskUploadScratch.resize(static_cast<size_t>(width)*height);
        for(unsigned y=0;y<height;++y)mask.CopyRow(r.maskUploadScratch.data()+static_cast<size_t>(y)*width,y,0,width,width);
        return r.maskUploadScratch.data();
    }
#ifdef TADR_MODEL_TEST
    FILE* g_testOverlayExport=nullptr;
    bool g_testExportWorld=false;

    bool ExportSprite(const Layer& layer,const Sprite& sprite,Renderer& r,bool masked,float opacity)
    {
        const unsigned kind=1u+layer.spriteMode;
        const int rect[]={int(layer.rect.left),int(layer.rect.bottom)-int(sprite.height),int(sprite.width),int(sprite.height)};
        const unsigned options[]={sprite.key,masked};
        FILE* file=g_testOverlayExport;
        const size_t area=static_cast<size_t>(sprite.width)*sprite.height;
        if(fwrite(&kind,sizeof(kind),1,file)!=1 || fwrite(rect,sizeof(int),4,file)!=4 ||
            fwrite(options,sizeof(unsigned),2,file)!=2 || fwrite(&opacity,sizeof(opacity),1,file)!=1 ||
            fwrite(sprite.pixels.data(),1,area,file)!=area)
            return false;
        if(layer.spriteMode==1 && fwrite(r.blendUploaded.data(),sizeof(float),1024,file)!=1024)
            return false;
        return !masked || fwrite(MaskUpload(r,layer.mask,sprite.width,sprite.height),1,area,file)==area;
    }
#endif
    bool DrawSprite(Renderer& r,const Layer& layer,unsigned width,unsigned height,unsigned outputWidth,unsigned outputHeight,bool setup=true)
    {
        if(!layer.sprite || !layer.unit || !PrepareSpritePixels(*layer.sprite) || layer.mask.size()!=layer.sprite->pixels.size())return false;
        const Sprite& sprite=*layer.sprite;Api& a=r.api;GLuint texture=0;
        a.ActiveTexture(TEX0);a.BindBuffer(0x88EC,0);glPixelStorei(GL_UNPACK_ALIGNMENT,1);glPixelStorei(GL_UNPACK_ROW_LENGTH,0);glPixelStorei(GL_UNPACK_SKIP_ROWS,0);glPixelStorei(GL_UNPACK_SKIP_PIXELS,0);
        auto found=r.sprites.find(&sprite);
        if(found==r.sprites.end())
        {
            while(!r.sprites.empty() && (r.sprites.size()>=4096 || r.spriteBytes+sprite.pixels.size()>16*1024*1024))
            {auto old=r.sprites.find(r.spriteLru.front());r.spriteLru.pop_front();glDeleteTextures(1,&old->second.texture);r.spriteBytes-=old->second.sprite->pixels.size();r.sprites.erase(old);}
            Renderer::SpriteTexture owned;owned.sprite=layer.sprite;glGenTextures(1,&owned.texture);glBindTexture(GL_TEXTURE_2D,owned.texture);Parameters();
            glTexImage2D(GL_TEXTURE_2D,0,GL_LUMINANCE8,sprite.width,sprite.height,0,GL_LUMINANCE,GL_UNSIGNED_BYTE,sprite.pixels.data());
            r.spriteBytes+=sprite.pixels.size();++r.spriteUploads;r.spriteLru.push_back(&sprite);owned.lru=r.spriteLru.end();--owned.lru;found=r.sprites.emplace(&sprite,std::move(owned)).first;
        }
        found->second.seen=++r.spriteClock;texture=found->second.texture;
        r.spriteLru.splice(r.spriteLru.end(),r.spriteLru,found->second.lru);
        if(setup)
        {
            a.BindFramebuffer(FBO,r.worldFbo);glDrawBuffer(COLOR);glViewport(0,0,outputWidth,outputHeight);glDisable(GL_DEPTH_TEST);glDepthMask(GL_FALSE);glEnable(GL_BLEND);a.BlendEquation(0x8006);
            glMatrixMode(GL_PROJECTION);glLoadIdentity();glOrtho(0,width,0,height,-1,1);glMatrixMode(GL_MODELVIEW);glLoadIdentity();a.UseProgram(r.spriteProgram);
            a.ActiveTexture(TEX0+1);glBindTexture(GL_TEXTURE_2D,r.palette);
        }
        a.ActiveTexture(TEX0+1);glBindTexture(GL_TEXTURE_2D,layer.spriteMode==1?SpriteBlendPalette(r,*layer.unit):r.palette);
        glBlendFunc(layer.spriteMode==2?GL_DST_COLOR:GL_ONE,layer.spriteMode==2?GL_ONE:GL_ONE_MINUS_SRC_ALPHA);
        a.ActiveTexture(TEX0);glBindTexture(GL_TEXTURE_2D,texture);
        bool masked=MaskHasZero(layer.mask);
#ifdef TADR_MODEL_TEST
        masked=masked || g_testSpriteMasks;
#endif
        if(masked){a.ActiveTexture(TEX0+2);glBindTexture(GL_TEXTURE_2D,r.spriteMask);Parameters();glTexImage2D(GL_TEXTURE_2D,0,GL_LUMINANCE8,sprite.width,sprite.height,0,GL_LUMINANCE,GL_UNSIGNED_BYTE,MaskUpload(r,layer.mask,sprite.width,sprite.height));++r.spriteMaskUploads;}
        const float opacity=layer.unit->opacity*(layer.spriteMode==1?2.f:1.f);
        a.Uniform1i(r.spriteMasked,masked?1:0);a.Uniform2f(r.spriteSize,static_cast<float>(sprite.width),static_cast<float>(sprite.height));a.Uniform1f(r.spriteKey,sprite.key);a.Uniform1f(r.spriteOpacity,opacity);
        a.Uniform1i(r.spriteLighting,layer.spriteMode==2?1:layer.spriteMode==1?2:0);
#ifdef TADR_MODEL_TEST
        if(g_testOverlayExport && !ExportSprite(layer,sprite,r,masked,opacity))return false;
#endif
        Quad(static_cast<float>(layer.rect.left),static_cast<float>(height)-layer.rect.bottom,static_cast<float>(sprite.width),static_cast<float>(sprite.height),true);++r.spriteDraws;return glGetError()==GL_NO_ERROR;
    }
    void PrepareModelCrops(Renderer& r,const WorldFrame& frame,unsigned outputWidth,unsigned outputHeight)
    {
        r.modelCrops.clear();
        LARGE_INTEGER cropNow={},cropFreq={};bool hasCropTime=false;
        for(const auto& layer:frame.layers)
        {
            if(!layer.draw || !layer.unit || !layer.unit->skinned || layer.sprite || layer.nano>=0 || layer.lineColor>=0)continue;
            const auto& u=*layer.unit;float left=0,top=0,right=0,bottom=0;bool first=true,good=true;
            if(!u.attached.empty() && !hasCropTime){QueryPerformanceCounter(&cropNow);QueryPerformanceFrequency(&cropFreq);hasCropTime=true;}
            auto collect=[&](auto&& self,const HardwareFrameBridge::Unit& value,UnitPose::Vec3 origin,unsigned depth)->void
            {
                float l,t,rgt,b;if(depth>=16 || !GpuModels::ProjectedBounds(*value.skinned,u.hotX,u.hotY,origin,l,t,rgt,b)){good=false;return;}
                if(depth>0 && u.skinned)
                {
                    const auto delta=GpuModels::ChildMotionDelta(u.skinned.get(),*value.skinned,origin,cropNow.QuadPart,cropFreq.QuadPart,GpuModels::LocalTiles());
                    l+=delta.x;rgt+=delta.x;t+=delta.y;b+=delta.y;
                }
                if(first){left=l;top=t;right=rgt;bottom=b;first=false;}else{left=(std::min)(left,l);top=(std::min)(top,t);right=(std::max)(right,rgt);bottom=(std::max)(bottom,b);}
                for(const auto& child:value.attached){auto offset=origin;offset.x+=child.offset.x;offset.y+=child.offset.y;offset.z+=child.offset.z;self(self,*child.unit,offset,depth+1);}
            };
            collect(collect,u,{},0);if(!good || first)continue;
            int padX=static_cast<int>(ceilf(1.5f+.25f*frame.width/outputWidth)),padY=static_cast<int>(ceilf(1.5f+.25f*frame.height/outputHeight));
            RECT crop={(std::max)(0,static_cast<int>(floorf(left))-padX),(std::max)(0,static_cast<int>(floorf(top))-padY),(std::min)(static_cast<int>(u.width),static_cast<int>(ceilf(right))+padX),(std::min)(static_cast<int>(u.height),static_cast<int>(ceilf(bottom))+padY)};
            if(crop.left<crop.right && crop.top<crop.bottom)r.modelCrops.emplace(&layer,crop);
        }
        GpuModels::FinishBatchDraw();
    }
    bool AtlasModel(const Renderer& r,const Layer& layer)
    {
        if(r.effectAtlasDisabled || !layer.draw || !layer.unit || !layer.unit->skinned || layer.sprite || layer.lineColor>=0 || layer.nano>=0 || !layer.unit->stockRGBA.empty())return false;
#ifdef TADR_MODEL_TEST
        if(g_testNoEffectAtlas)return false;
#endif
        const auto& u=*layer.unit;
#ifdef TADR_MODEL_TEST
        if(g_testR20Submission){const auto& m=*u.skinned;if(!layer.effect || m.shadow || m.constructing || m.lit || m.previous || m.current.pieces.size()!=1 || !u.attached.empty() || u.opacity!=1)return false;}
#endif
        unsigned sx=u.rasterScale,sy=u.rasterScaleY?u.rasterScaleY:sx;
        unsigned dimension=(std::min)(2048u,static_cast<unsigned>((std::max)(0,r.maxTextureSize)));
        auto crop=r.modelCrops.find(&layer);
        unsigned width=crop==r.modelCrops.end()?u.width:crop->second.right-crop->second.left,height=crop==r.modelCrops.end()?u.height:crop->second.bottom-crop->second.top;
#ifdef TADR_MODEL_TEST
        if(g_testR20Submission){width=u.width;height=u.height;}
#endif
        return width && height && width*sx+2<=dimension && height*sy+2<=dimension;
    }
    bool PrepareSpriteAtlas(Renderer& r,const WorldFrame& frame)
    {
        if(!r.atlasProgram || r.atlasDisabled)return false;
#ifdef TADR_MODEL_TEST
        if(g_testNoSpriteAtlas || g_testSpriteMasks)return false;
#endif
        try
        {
            if(!r.maxTextureSize)glGetIntegerv(GL_MAX_TEXTURE_SIZE,&r.maxTextureSize);
            unsigned dimension=r.atlasDimension;
            if(!dimension){GLint maximum=0;glGetIntegerv(GL_MAX_TEXTURE_SIZE,&maximum);dimension=(std::min)(4096u,static_cast<unsigned>((std::max)(0,maximum)));}
#ifdef TADR_MODEL_TEST
            if(g_testAtlasLimit)dimension=g_testAtlasLimit;
#endif
            if(!dimension)return false;
            if(dimension!=r.atlasDimension)
            {
                if(r.atlasTexture)glDeleteTextures(1,&r.atlasTexture);if(r.atlasMaskTexture)glDeleteTextures(1,&r.atlasMaskTexture);
                r.atlasPixels.clear();r.atlasTexture=r.atlasMaskTexture=0;r.atlasMaskHeight=r.maskPitch=r.maskRowsCached=0;r.atlasSprites.clear();r.atlasX=r.atlasY=r.atlasRow=0;r.atlasDimension=dimension;
            }
            size_t count=frame.layers.empty()?1:frame.layers.size();r.atlasEligible.assign(count,0);r.atlasMasks.assign(count,Renderer::AtlasMask{});
            unsigned packing=ModernMasks() && PackedMasks()?8:1,maskDimension=dimension*packing;
            unsigned maskX=0,maskY=0,maskRow=0,maskRows=0;
            auto& needed=r.atlasNeeded;needed.clear();r.maskOrder.clear();
#ifdef TADR_MODEL_TEST
            std::unordered_set<const Sprite*> oldSeen;
#endif
            for(size_t i=0;i<count;++i)
            {
                const Layer& layer=frame.layers.empty()?static_cast<const Layer&>(frame):frame.layers[i];
                bool effect=AtlasModel(r,layer);
#ifdef TADR_MODEL_TEST
                if(g_testR20Submission && layer.lineColor>=0)continue;
#endif
                if(!layer.draw || !layer.unit || (!layer.sprite && !effect && layer.lineColor<0) || layer.mask.size()!=static_cast<size_t>(layer.unit->width)*layer.unit->height)continue;
                if(layer.sprite && !PrepareSpritePixels(*layer.sprite))return false;
                RECT crop=layer.sprite?layer.sprite->visible:RECT{0,0,static_cast<LONG>(layer.unit->width),static_cast<LONG>(layer.unit->height)};
                const RECT& draw=layer.sprite && layer.spriteMode==2?layer.sprite->lightVisible:crop;
                if(draw.left>=draw.right || draw.top>=draw.bottom){r.atlasEligible[i]=2;continue;}
                bool masked=false,coverage=false;
#ifdef TADR_MODEL_TEST
                if(g_testR24Mode)
                {
                    for(LONG row=crop.top;row<crop.bottom;++row)
                    {
                        const BYTE* first=layer.mask.data()+static_cast<size_t>(row)*layer.unit->width+crop.left;const BYTE* last=first+crop.right-crop.left;
                        masked=masked || std::find(first,last,BYTE(0))!=last;coverage=coverage || std::any_of(first,last,[](BYTE value){return value>=128;});
                    }
                }
                else
#endif
                {
                    unsigned flags=layer.mask.Classify(crop,layer.unit->width);
                    masked=(flags&1)!=0;coverage=(flags&2)!=0;
                }
                if(masked && !coverage){r.atlasEligible[i]=2;continue;}
                if(masked)
                {
                    if(r.atlasMaskDisabled)continue;
                    unsigned w=crop.right-crop.left,h=crop.bottom-crop.top,x=maskX,y=maskY,row=maskRow;
                    if(w>maskDimension || h>dimension)continue;
                    if(ModernEffectCapture()){r.maskOrder.push_back(i);r.atlasMasks[i].masked=true;}
                    else
                    {
                        if(x+w>maskDimension){x=0;y+=row;row=0;}
                        if(y+h>dimension)continue;
                        r.atlasMasks[i]={x,y,true};maskX=x+w;maskY=y;maskRow=(std::max)(row,h);maskRows=(std::max)(maskRows,y+h);
                    }
                }
                r.atlasEligible[i]=1;if(layer.sprite)
                {
#ifdef TADR_MODEL_TEST
                    if(!ModernEffectCapture()){if(oldSeen.insert(layer.sprite.get()).second)needed.push_back(layer.sprite);}else
#endif
                    needed.push_back(layer.sprite);
                }
            }
            if(ModernEffectCapture())
            {
                auto cropOf=[&](size_t i){const Layer& l=frame.layers.empty()?static_cast<const Layer&>(frame):frame.layers[i];return l.sprite?l.sprite->visible:RECT{0,0,static_cast<LONG>(l.unit->width),static_cast<LONG>(l.unit->height)};};
                std::sort(r.maskOrder.begin(),r.maskOrder.end(),[&](size_t a,size_t b){RECT x=cropOf(a),y=cropOf(b);return x.bottom-x.top>y.bottom-y.top;});
                for(size_t i:r.maskOrder){RECT c=cropOf(i);unsigned w=c.right-c.left,h=c.bottom-c.top,aligned=(w+packing-1)/packing*packing;if(maskX+aligned>maskDimension){maskX=0;maskY+=maskRow;maskRow=0;}if(maskY+h>dimension){r.atlasEligible[i]=0;r.atlasMasks[i].masked=false;continue;}r.atlasMasks[i]={maskX,maskY,true};maskX+=aligned;maskRow=(std::max)(maskRow,h);maskRows=(std::max)(maskRows,maskY+h);}
            }
            if(std::none_of(r.atlasEligible.begin(),r.atlasEligible.end(),[](BYTE v){return v!=0;}))return false;
            if(ModernEffectCapture()){std::sort(needed.begin(),needed.end(),[](const auto& a,const auto& b){return std::less<const Sprite*>()(a.get(),b.get());});
            needed.erase(std::unique(needed.begin(),needed.end()),needed.end());}
            auto& additions=r.atlasAdditions;
            unsigned endX=0,endY=0,endRow=0;
            auto plan=[&](bool reset)
            {
                additions.clear();unsigned x=reset?0:r.atlasX,y=reset?0:r.atlasY,row=reset?0:r.atlasRow;
                size_t entries=reset?0:r.atlasSprites.size();
                for(const auto& sprite:needed)
                {
                    if(!reset && r.atlasSprites.count(sprite.get()))continue;
                    unsigned w=sprite->visible.right-sprite->visible.left,h=sprite->visible.bottom-sprite->visible.top;
                    if(!w || !h || w>dimension || h>dimension || ++entries>4096)return false;
                    if(x+w>dimension){x=0;y+=row;row=0;}
                    if(y+h>dimension)return false;
                    additions.push_back({sprite,x,y});x+=w;row=(std::max)(row,h);
                }
                endX=x;endY=y;endRow=row;return true;
            };
            bool reset=false;if(!plan(false)){reset=true;if(!plan(true))return false;}
            Api& a=r.api;a.BindBuffer(0x88EC,0);a.ActiveTexture(TEX0);
            glPixelStorei(GL_UNPACK_ALIGNMENT,1);glPixelStorei(GL_UNPACK_ROW_LENGTH,0);glPixelStorei(GL_UNPACK_SKIP_ROWS,0);glPixelStorei(GL_UNPACK_SKIP_PIXELS,0);
            if(!r.atlasTexture)
            {
                glGenTextures(1,&r.atlasTexture);glBindTexture(GL_TEXTURE_2D,r.atlasTexture);Parameters();
                glTexImage2D(GL_TEXTURE_2D,0,GL_LUMINANCE8,dimension,dimension,0,GL_LUMINANCE,GL_UNSIGNED_BYTE,nullptr);++r.atlasStorageAllocations;
            }
            else glBindTexture(GL_TEXTURE_2D,r.atlasTexture);
            LARGE_INTEGER uploadStart;QueryPerformanceCounter(&uploadStart);
            // Rollover invalidates coordinates, not texture storage. Every mapped
            // rectangle below is uploaded before use; unmapped texels are never
            // sampled. Re-specifying an equally sized texture here can stall the
            // driver and is unnecessary for pixel correctness or bounded memory.
            if(reset){r.atlasSprites.clear();++r.atlasResets;}
            size_t addedPixels=0;unsigned firstRow=dimension,lastRow=0;
            for(const auto& entry:additions){const RECT& c=entry.sprite->visible;addedPixels+=static_cast<size_t>(c.right-c.left)*(c.bottom-c.top);firstRow=(std::min)(firstRow,entry.y);lastRow=(std::max)(lastRow,entry.y+static_cast<unsigned>(c.bottom-c.top));}
            bool packed=ModernEffectCapture() && additions.size()>=16 && static_cast<size_t>(lastRow-firstRow)*dimension<=addedPixels*4;
            if(ModernEffectCapture() && !additions.empty() && r.atlasPixels.empty())r.atlasPixels.resize(static_cast<size_t>(dimension)*dimension);
            for(const auto& entry:additions)
            {
                const Sprite& sprite=*entry.sprite;
                const RECT& crop=sprite.visible;glPixelStorei(GL_UNPACK_ROW_LENGTH,sprite.width);
                if(ModernEffectCapture())for(LONG y=crop.top;y<crop.bottom;++y)memcpy(r.atlasPixels.data()+static_cast<size_t>(entry.y+y-crop.top)*dimension+entry.x,sprite.pixels.data()+static_cast<size_t>(y)*sprite.width+crop.left,crop.right-crop.left);
                if(!packed){glTexSubImage2D(GL_TEXTURE_2D,0,entry.x,entry.y,crop.right-crop.left,crop.bottom-crop.top,GL_LUMINANCE,GL_UNSIGNED_BYTE,sprite.pixels.data()+static_cast<size_t>(crop.top)*sprite.width+crop.left);++r.atlasUploadCalls;r.atlasUploadBytes+=(crop.right-crop.left)*(crop.bottom-crop.top);}
                Renderer::AtlasSprite owned;owned.sprite=entry.sprite;owned.x=entry.x;owned.y=entry.y;r.atlasSprites.emplace(&sprite,std::move(owned));++r.atlasUploads;
            }
            if(packed){glPixelStorei(GL_UNPACK_ROW_LENGTH,dimension);glTexSubImage2D(GL_TEXTURE_2D,0,0,firstRow,dimension,lastRow-firstRow,GL_LUMINANCE,GL_UNSIGNED_BYTE,r.atlasPixels.data()+static_cast<size_t>(firstRow)*dimension);++r.atlasUploadCalls;r.atlasUploadBytes+=dimension*(lastRow-firstRow);}
            r.atlasUploadMs=Since(uploadStart);needed.clear();additions.clear();r.atlasX=endX;r.atlasY=endY;r.atlasRow=endRow;
            glPixelStorei(GL_UNPACK_ROW_LENGTH,0);
            if(glGetError()!=GL_NO_ERROR){r.atlasDisabled=true;r.atlasSprites.clear();Log("SPRITE-ATLAS disabled=allocation/upload legacySprites=retained");return false;}
            if(maskRows)
            {
                LARGE_INTEGER maskStart;QueryPerformanceCounter(&maskStart);
                unsigned usedWidth=0;
                for(size_t i=0;i<count;++i)if(r.atlasEligible[i]==1 && r.atlasMasks[i].masked){const Layer& l=frame.layers.empty()?static_cast<const Layer&>(frame):frame.layers[i];unsigned w=l.sprite?l.sprite->visible.right-l.sprite->visible.left:l.unit->width;usedWidth=(std::max)(usedWidth,(r.atlasMasks[i].x+w+packing-1)/packing);}
                unsigned pitch=ModernMasks()?(std::min)(dimension,(usedWidth+63)&~63u):dimension;
                bool dirty=!ModernMasks() || !r.atlasMaskTexture || pitch!=r.maskPitch || maskRows>r.maskRowsCached || packing!=r.maskPacking;
                bool full=dirty;r.maskDirtyLeft.assign(maskRows,pitch);r.maskDirtyRight.assign(maskRows,0);
                r.atlasMaskData.resize(static_cast<size_t>(pitch)*maskRows);r.maskRowScratch.resize(pitch);
                for(size_t i=0;i<count;++i)if(r.atlasEligible[i]==1 && r.atlasMasks[i].masked)
                {
                    const Layer& layer=frame.layers.empty()?static_cast<const Layer&>(frame):frame.layers[i];RECT crop=layer.sprite?layer.sprite->visible:RECT{0,0,static_cast<LONG>(layer.unit->width),static_cast<LONG>(layer.unit->height)};const auto& mask=r.atlasMasks[i];
                    for(LONG row=crop.top;row<crop.bottom;++row)
                    {
                        BYTE* destination=r.atlasMaskData.data()+static_cast<size_t>(mask.y+row-crop.top)*pitch+mask.x/packing;unsigned pixels=crop.right-crop.left,w=(pixels+packing-1)/packing;
                        auto copy=[&](BYTE* output){if(packing==8)layer.mask.CopyPackedRow(output,row,crop.left,pixels,layer.unit->width);else layer.mask.CopyRow(output,row,crop.left,pixels,layer.unit->width);};
                        if(!full)
                        {
                            copy(r.maskRowScratch.data());
                            if(memcmp(destination,r.maskRowScratch.data(),w))
                            {
                                unsigned left=0,right=w;while(destination[left]==r.maskRowScratch[left])++left;while(destination[right-1]==r.maskRowScratch[right-1])--right;
                                unsigned y=mask.y+row-crop.top;r.maskDirtyLeft[y]=(std::min)(r.maskDirtyLeft[y],mask.x/packing+left);r.maskDirtyRight[y]=(std::max)(r.maskDirtyRight[y],mask.x/packing+right);
                                dirty=true;memcpy(destination+left,r.maskRowScratch.data()+left,right-left);
                            }
                        }
                        else copy(destination);
                    }
                }
                a.ActiveTexture(TEX0+2);if(!r.atlasMaskTexture){glGenTextures(1,&r.atlasMaskTexture);}glBindTexture(GL_TEXTURE_2D,r.atlasMaskTexture);Parameters();
                unsigned height=(std::max)(16u,r.atlasMaskHeight);while(height<maskRows)height*=2;height=(std::min)(height,dimension);
                if(height!=r.atlasMaskHeight){glTexImage2D(GL_TEXTURE_2D,0,GL_LUMINANCE8,dimension,height,0,GL_LUMINANCE,GL_UNSIGNED_BYTE,nullptr);r.atlasMaskHeight=height;dirty=full=true;}
                if(dirty)
                {
                    std::vector<RECT> changes;RECT bounds={static_cast<LONG>(pitch),static_cast<LONG>(maskRows),0,0};
                    if(!full)for(unsigned y=0;y<maskRows;++y)if(r.maskDirtyRight[y])
                    {
                        RECT row={static_cast<LONG>(r.maskDirtyLeft[y]),static_cast<LONG>(y),static_cast<LONG>(r.maskDirtyRight[y]),static_cast<LONG>(y+1)};
                        bounds.left=(std::min)(bounds.left,row.left);bounds.top=(std::min)(bounds.top,row.top);bounds.right=(std::max)(bounds.right,row.right);bounds.bottom=row.bottom;
                        if(!changes.empty() && changes.back().bottom==row.top && changes.back().left==row.left && changes.back().right==row.right)changes.back().bottom=row.bottom;
                        else if(changes.size()<=16)changes.push_back(row);
                    }
                    if(full)changes.assign(1,RECT{0,0,static_cast<LONG>(pitch),static_cast<LONG>(maskRows)});
                    else if(changes.size()>16)changes.assign(1,bounds);
                    glPixelStorei(GL_UNPACK_ROW_LENGTH,pitch);
                    for(const RECT& change:changes){unsigned w=change.right-change.left,h=change.bottom-change.top;glTexSubImage2D(GL_TEXTURE_2D,0,change.left,change.top,w,h,GL_LUMINANCE,GL_UNSIGNED_BYTE,r.atlasMaskData.data()+static_cast<size_t>(change.top)*pitch+change.left);++r.maskUploadCalls;r.maskUploadBytes+=w*h;}
                    glPixelStorei(GL_UNPACK_ROW_LENGTH,0);++r.atlasMaskUploads;
                }else ++r.maskUploadSkips;
                r.maskPitch=pitch;r.maskRowsCached=maskRows;r.maskPacking=packing;r.maskUploadMs=Since(maskStart);
                if(glGetError()!=GL_NO_ERROR)
                {
                    r.atlasMaskDisabled=true;for(size_t i=0;i<count;++i)if(r.atlasMasks[i].masked)r.atlasEligible[i]=0;
                    Log("MASK-ATLAS disabled=allocation/upload legacyMaskedSprites=retained");
                }
            }
            return true;
        }
        catch(...){r.atlasDisabled=true;r.atlasSprites.clear();Log("SPRITE-ATLAS disabled=CPU allocation legacySprites=retained");return false;}
    }
    bool DrawSpriteAtlasRun(Renderer& r,const WorldFrame& frame,size_t& at,unsigned outputWidth,unsigned outputHeight)
    {
        Api& a=r.api;const Layer& first=frame.layers.empty()?static_cast<const Layer&>(frame):frame.layers[at];int mode=first.spriteMode;
        size_t count=frame.layers.empty()?1:frame.layers.size(),end=at;const HardwareFrameBridge::Unit* blendUnit=nullptr;
        for(;end<count;++end)
        {
            const auto& layer=frame.layers.empty()?static_cast<const Layer&>(frame):frame.layers[end];if(!layer.draw)continue;
            bool effect=end<r.effectTiles.size() && r.effectTiles[end].page>=0;
            if((!layer.sprite && !effect && layer.lineColor<0) || !r.atlasEligible[end] || ((layer.sprite && layer.spriteMode==2)!=(mode==2)))break;
            if(layer.sprite && layer.spriteMode==1 && r.atlasEligible[end]!=2)
            {
                if(blendUnit && (blendUnit->blend!=layer.unit->blend || memcmp(blendUnit->palette,layer.unit->palette,1024)))break;
                blendUnit=layer.unit.get();
            }
        }
        GLuint palette=blendUnit?SpriteBlendPalette(r,*blendUnit):r.palette;
        a.BindFramebuffer(FBO,r.worldFbo);glDrawBuffer(COLOR);glViewport(0,0,outputWidth,outputHeight);glDisable(GL_DEPTH_TEST);glDepthMask(GL_FALSE);glEnable(GL_BLEND);a.BlendEquation(0x8006);
        glBlendFunc(mode==2?GL_DST_COLOR:GL_ONE,mode==2?GL_ONE:GL_ONE_MINUS_SRC_ALPHA);
        glMatrixMode(GL_PROJECTION);glLoadIdentity();glOrtho(0,frame.width,0,frame.height,-1,1);glMatrixMode(GL_MODELVIEW);glLoadIdentity();a.UseProgram(r.atlasProgram);
        a.ActiveTexture(TEX0+1);glBindTexture(GL_TEXTURE_2D,palette);a.ActiveTexture(TEX0+2);glBindTexture(GL_TEXTURE_2D,r.atlasMaskTexture);a.ActiveTexture(TEX0);glBindTexture(GL_TEXTURE_2D,r.atlasTexture);
        a.Uniform2f(r.atlasSize,static_cast<float>(r.atlasDimension),static_cast<float>(r.atlasDimension));a.Uniform1i(r.atlasLighting,mode==2?1:0);
        a.Uniform2f(r.atlasMaskSize,static_cast<float>(r.atlasDimension),static_cast<float>((std::max)(1u,r.atlasMaskHeight)));
        a.Uniform1f(r.atlasMaskPacking,static_cast<float>(r.maskPacking));
        for(unsigned p=0;p<4;++p){a.ActiveTexture(TEX0+3+p);glBindTexture(GL_TEXTURE_2D,r.effectPages[p].color);a.Uniform2f(r.atlasPageSize[p],static_cast<float>((std::max)(1u,r.effectPages[p].width)),static_cast<float>((std::max)(1u,r.effectPages[p].height)));}
        a.ActiveTexture(TEX0);
        glBegin(GL_QUADS);
        for(size_t j=at;j<end;++j)
        {
            const Layer& layer=frame.layers.empty()?static_cast<const Layer&>(frame):frame.layers[j];
            if(!layer.draw){at=j;continue;}
            bool effect=j<r.effectTiles.size() && r.effectTiles[j].page>=0;
            if((!layer.sprite && !effect && layer.lineColor<0) || !r.atlasEligible[j] || ((layer.sprite && layer.spriteMode==2)!=(mode==2)))break;
            if(r.atlasEligible[j]==2){at=j;continue;}
            if(layer.lineColor>=0)
            {
                const auto& mask=r.atlasMasks[j];const auto& u=*layer.unit;float w=static_cast<float>(u.width),h=static_cast<float>(u.height),x=static_cast<float>(layer.rect.left),y=static_cast<float>(frame.height)-layer.rect.bottom;
                auto motion=ComposedLineMotion(r,layer,frame.width,frame.height,outputWidth,outputHeight);a.MultiTexCoord4f(TEX0+1,layer.lineX0+.5f+layer.lineFractions[0]+motion.x,layer.lineY0+.5f+layer.lineFractions[1]+motion.y,layer.lineX1+.5f+layer.lineFractions[2]+motion.x,layer.lineY1+.5f+layer.lineFractions[3]+motion.y);
                a.MultiTexCoord4f(TEX0+2,x,static_cast<float>(layer.rect.top),w,h);
                a.MultiTexCoord4f(TEX0+4,0,0,w,h);
                a.MultiTexCoord4f(TEX0+3,static_cast<float>(mask.x),static_cast<float>(mask.y),mask.masked?1.f:0.f,(u.rasterScale>1 || u.rasterScaleY>1)?-1.f:-2.f);
                const DWORD rgba=LineColorRgba(layer);const BYTE* c=reinterpret_cast<const BYTE*>(&rgba);glColor4f(c[0]/255.f,c[1]/255.f,c[2]/255.f,1);
                glTexCoord2f(0,1);glVertex2f(x,y);glTexCoord2f(1,1);glVertex2f(x+w,y);glTexCoord2f(1,0);glVertex2f(x+w,y+h);glTexCoord2f(0,0);glVertex2f(x,y+h);
                if(mask.masked)++r.atlasMaskQuads;at=j;++r.atlasLineQuads;continue;
            }
            if(effect)
            {
                const auto& tile=r.effectTiles[j];const auto& mask=r.atlasMasks[j];const auto& u=*layer.unit;
                a.MultiTexCoord4f(TEX0+1,static_cast<float>(tile.width),static_cast<float>(tile.height),0,u.opacity);
                a.MultiTexCoord4f(TEX0+2,static_cast<float>(tile.x),static_cast<float>(tile.y),static_cast<float>(u.width),static_cast<float>(u.height));
                auto motion=r.localTravel?ComposedMotion(r,*u.skinned,frame.width,frame.height,outputWidth,outputHeight):UnitPose::Vec3{};
                a.MultiTexCoord4f(TEX0+4,tile.crop.left+motion.x,tile.crop.top+motion.y,static_cast<float>(tile.crop.right-tile.crop.left),static_cast<float>(tile.crop.bottom-tile.crop.top));
                a.MultiTexCoord4f(TEX0+3,static_cast<float>(mask.x),static_cast<float>(mask.y),mask.masked?1.f:0.f,static_cast<float>(tile.page+1));if(mask.masked)++r.atlasMaskQuads;
                float x=layer.rect.left+tile.crop.left+motion.x,y=static_cast<float>(frame.height)-layer.rect.top-tile.crop.bottom-motion.y,w=static_cast<float>(tile.crop.right-tile.crop.left),h=static_cast<float>(tile.crop.bottom-tile.crop.top);
                glTexCoord2f(0,1);glVertex2f(x,y);glTexCoord2f(1,1);glVertex2f(x+w,y);glTexCoord2f(1,0);glVertex2f(x+w,y+h);glTexCoord2f(0,0);glVertex2f(x,y+h);
                at=j;++r.effectAtlasQuads;continue;
            }
            auto entry=r.atlasSprites.find(layer.sprite.get());if(entry==r.atlasSprites.end()){glEnd();return false;}
            const Sprite& sprite=*layer.sprite;const RECT& crop=sprite.visible;const RECT& draw=mode==2?sprite.lightVisible:crop;
            float x=static_cast<float>(layer.rect.left+draw.left),y=static_cast<float>(frame.height)-layer.rect.top-draw.bottom;
            float w=static_cast<float>(crop.right-crop.left),h=static_cast<float>(crop.bottom-crop.top);
            float dw=static_cast<float>(draw.right-draw.left),dh=static_cast<float>(draw.bottom-draw.top);
            float u0=(draw.left-crop.left)/w,u1=(draw.right-crop.left)/w,v0=(draw.top-crop.top)/h,v1=(draw.bottom-crop.top)/h;
            a.MultiTexCoord4f(TEX0+1,w,h,static_cast<float>(sprite.key),layer.unit->opacity*(layer.spriteMode==1?-2.f:1.f));
            a.MultiTexCoord4f(TEX0+2,static_cast<float>(entry->second.x),static_cast<float>(entry->second.y),w,h);
            a.MultiTexCoord4f(TEX0+4,0,0,w,h);
            const auto& mask=r.atlasMasks[j];a.MultiTexCoord4f(TEX0+3,static_cast<float>(mask.x),static_cast<float>(mask.y),mask.masked?1.f:0.f,0);if(mask.masked)++r.atlasMaskQuads;
            glTexCoord2f(u0,v1);glVertex2f(x,y);glTexCoord2f(u1,v1);glVertex2f(x+dw,y);glTexCoord2f(u1,v0);glVertex2f(x+dw,y+dh);glTexCoord2f(u0,v0);glVertex2f(x,y+dh);
            at=j;++r.atlasQuads;
            r.atlasOriginalPixels+=static_cast<unsigned long long>(sprite.width)*sprite.height;r.atlasRasterPixels+=static_cast<unsigned long long>(draw.right-draw.left)*(draw.bottom-draw.top);
        }
        glEnd();++r.atlasDraws;++r.spriteDraws;return glGetError()==GL_NO_ERROR;
    }
    void Label(float x,float y)
    {
        const char* word="GPU PREVIEW";
        const BYTE glyph[][7]={{14,16,16,23,17,17,14},{30,17,17,30,16,16,16},{17,17,17,17,17,17,14},
            {30,17,17,30,20,18,17},{31,16,16,30,16,16,31},{17,17,17,17,17,10,4},{14,4,4,4,4,4,14},{17,17,17,21,21,21,10}};
        glColor4f(.9f,.95f,1,1);glBegin(GL_QUADS);
        for(int c=0;word[c];++c)
        {
            const char* letters="GPUREVIW";const char* p=strchr(letters,word[c]);if(!p)continue;
            for(int row=0;row<7;++row)for(int col=0;col<5;++col)if(glyph[p-letters][row]&(1<<(4-col)))
            {float sx=x+c*12.0f+col*2,sy=y+(6-row)*2.0f;glVertex2f(sx,sy);glVertex2f(sx+2,sy);glVertex2f(sx+2,sy+2);glVertex2f(sx,sy+2);}
        }
        glEnd();
    }
    void BeginTiming(Renderer& r,unsigned long long serial,State& state,unsigned frame=0)
    {
        if(r.queries[0] && !state.queryAttempted)
        {
            state.queryAttempted=true;
            for(int i=0;i<2;++i)if(r.pending[i])
            {
                GLint available=0;r.api.GetQueryObjectiv(r.queries[i],0x8867,&available);
                if(available){r.api.GetQueryObjectui64v(r.queries[i],0x8866,&r.gpuNs);r.gpuSerial=r.querySerial[i];r.gpuFrame=r.queryFrame[i];r.gpuRerender=r.queryRerender[i];r.pending[i]=false;}
            }
            GLint foreign=0;r.api.GetQueryiv(0x88BF,0x8865,&foreign);
            unsigned slot=r.queryNext%2;
            if(!foreign && !state.queryBegun && !r.pending[slot])
            {r.api.BeginQuery(0x88BF,r.queries[slot]);state.queryBegun=true;r.pending[slot]=true;r.querySerial[slot]=serial;r.queryFrame[slot]=frame;r.queryRerender[slot]=r.serial!=serial;++r.queryNext;}
        }
    }
    bool PrepareUnit(Renderer& r,const HardwareFrameBridge::Unit& u,unsigned long long serial,State& state)
    {
        if(!r.ready && !Initialize(r)){r.failed=true;return false;}
        BeginTiming(r,serial,state);
        if(r.serial!=serial || u.skinned){if(!RenderUnit(r,u)){r.failed=true;Log("fallback=unit shader/FBO failure");return false;}r.serial=serial;}
        return true;
    }
    bool DrawPreview(Renderer& r,const HardwareFrameBridge::Unit& u,unsigned long long serial,bool panel,State& state)
    {
        GLint viewport[4];glGetIntegerv(GL_VIEWPORT,viewport);
        if(viewport[2]<1 || viewport[3]<1 || !PrepareUnit(r,u,serial,state))return false;
        Api& a=r.api;a.BindFramebuffer(FBO,state.fbo);glDrawBuffer(state.drawBuffer);glViewport(viewport[0],viewport[1],viewport[2],viewport[3]);
        glDisable(GL_SCISSOR_TEST);glDisable(GL_CULL_FACE);glDisable(GL_DEPTH_TEST);glDisable(GL_ALPHA_TEST);glDisable(GL_STENCIL_TEST);
        glDisable(GL_COLOR_LOGIC_OP);glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);glDepthMask(GL_FALSE);
        glMatrixMode(GL_PROJECTION);glLoadIdentity();glOrtho(0,viewport[2],0,viewport[3],-1,1);glMatrixMode(GL_MODELVIEW);glLoadIdentity();
        for(int i=0;i<3;++i){a.ActiveTexture(TEX0+i);glDisable(GL_TEXTURE_2D);}
        a.ActiveTexture(TEX0);a.UseProgram(0);glDisable(GL_BLEND);
        float scale=panel ? std::min(2.0f,std::min(220.0f/u.width,220.0f/u.height)) : 1.0f;
        float width=u.width*scale,height=u.height*scale;
        float panelWidth=std::max(width,144.0f);
        float panelX=panel ? std::max(6.0f,viewport[2]-panelWidth-24) : 0;
        float x=panel ? panelX+(panelWidth-width)*.5f : 0,y=panel ? 24.0f : 0;
        if(panel){glColor4f(.06f,.07f,.09f,1);Quad(panelX-6,y-6,panelWidth+12,height+36);Label(panelX,y+height+8);}
        a.UseProgram(r.composite);a.Uniform1f(a.GetUniformLocation(r.composite,"travelClip"),0);a.Uniform2f(a.GetUniformLocation(r.composite,"size"),static_cast<float>(u.width*r.scale),static_cast<float>(u.height*r.scaleY));
        a.Uniform2f(a.GetUniformLocation(r.composite,"sourceScale"),1,1);
        a.Uniform2f(a.GetUniformLocation(r.composite,"imageScale"),1,1);a.Uniform2f(a.GetUniformLocation(r.composite,"imageOffset"),0,0);
        a.Uniform1f(a.GetUniformLocation(r.composite,"masked"),0);
        a.Uniform1f(a.GetUniformLocation(r.composite,"hasReference"),0);
        a.Uniform1f(a.GetUniformLocation(r.composite,"opacity"),u.opacity);
        // The stock sprite projection stores TA's top row in GL's bottom row.
        glBindTexture(GL_TEXTURE_2D,r.color);glEnable(GL_BLEND);a.BlendEquation(0x8006);glBlendFunc(GL_ONE,GL_ONE_MINUS_SRC_ALPHA);Quad(x,y,width,height,true);
        if(panel && r.placement.valid && r.placement.width && r.placement.height && InterlockedCompareExchange(&g_mark,0,0))
        {
            const Placement& p=r.placement;
            float sx=static_cast<float>(viewport[2])/p.width,sy=static_cast<float>(viewport[3])/p.height;
            float left=(p.rect.left+.5f)*sx,right=(p.rect.right-.5f)*sx;
            float bottom=viewport[3]-(p.rect.bottom-.5f)*sy,top=viewport[3]-(p.rect.top+.5f)*sy;
            a.UseProgram(0);glDisable(GL_BLEND);glColor4f(0,.9f,1,1);glLineWidth(1);glDisable(GL_LINE_SMOOTH);
            glBegin(GL_LINE_LOOP);glVertex2f(left,bottom);glVertex2f(right,bottom);glVertex2f(right,top);glVertex2f(left,top);glEnd();
        }
        return glGetError()==GL_NO_ERROR;
    }
    // Render independent native model tiles before painter composition,
    // avoiding a target/clear round trip per subject. Bounded chunks retain
    // painter order when a frame exceeds the four reusable target pages.
    bool PrepareModelAtlasChunk(Renderer& r,const WorldFrame& frame,size_t first)
    {
        r.effectTiles.clear();
#ifdef TADR_MODEL_TEST
        if(g_testR20Submission && first)return false;
#endif
        if(r.effectAtlasDisabled || !frame.backgroundPrepared || frame.layers.size()<16)return false;
#ifdef TADR_MODEL_TEST
        if(g_testNoEffectAtlas)return false;
#endif
        try
        {
            if(!r.maxTextureSize)glGetIntegerv(GL_MAX_TEXTURE_SIZE,&r.maxTextureSize);
            unsigned dimension=(std::min)(2048u,static_cast<unsigned>((std::max)(0,r.maxTextureSize)));
#ifdef TADR_MODEL_TEST
            if(g_testModelPageSide)dimension=g_testModelPageSide;
#endif
            if(dimension<16)return false;
            if(first==0 && std::count_if(frame.layers.begin(),frame.layers.end(),[&](const Layer& layer){return AtlasModel(r,layer);})<16)return false;
            unsigned page=0,x=0,y=0,row=0,selected=0;unsigned used[4]={};r.modelAtlasEnd=frame.layers.size();
            r.effectTiles.resize(frame.layers.size());
            for(size_t i=first;i<frame.layers.size();++i)
            {
                const auto& layer=frame.layers[i];if(!AtlasModel(r,layer) || i>=r.atlasEligible.size() || r.atlasEligible[i]!=1)continue;
                const auto& u=*layer.unit;auto found=r.modelCrops.find(&layer);RECT crop=found==r.modelCrops.end()?RECT{0,0,static_cast<LONG>(u.width),static_cast<LONG>(u.height)}:found->second;
#ifdef TADR_MODEL_TEST
                if(g_testR20Submission)crop={0,0,static_cast<LONG>(u.width),static_cast<LONG>(u.height)};
#endif
                unsigned sx=u.rasterScale,sy=u.rasterScaleY?u.rasterScaleY:sx,w=(crop.right-crop.left)*sx,h=(crop.bottom-crop.top)*sy;
                if(x+w+2>dimension){x=0;y+=row;row=0;}
                if(y+h+2>dimension){++page;x=y=row=0;}
                if(page>=4){r.modelAtlasEnd=i;break;}
                r.effectTiles[i]={static_cast<int>(page),x+1,y+1,w,h,sx,sy,crop};
                x+=w+2;row=(std::max)(row,h+2);used[page]=(std::max)(used[page],y+h+2);++selected;
            }
            if(!selected)return false;r.effectAtlasModels+=selected;++r.modelAtlasChunks;
            std::vector<BYTE> done(r.effectTiles.size(),0);
            // Index once per chunk instead of scanning every sprite/model for
            // each unrelated unit type while looking for compatible instances.
            using Candidate=std::pair<const GpuModels::Mesh*,size_t>;std::vector<Candidate> candidates;candidates.reserve(selected);
            std::vector<const GpuModels::Mesh*> materialKeys(r.effectTiles.size(),nullptr),effectMaterials;
            std::map<const GpuModels::Mesh*,const GpuModels::Mesh*> knownMaterials;
            auto mergeEffect=[&](const Layer& layer){return layer.effect && !layer.unit->skinned->shadow && layer.unit->skinned->current.pieces.size()==1 && layer.unit->skinned->mesh->vertices.size()<=1024
#ifdef TADR_MODEL_TEST
                && !g_testR22Mode && !g_testR20Submission
#endif
                ;};
            for(size_t i=first;i<r.effectTiles.size();++i)if(r.effectTiles[i].page>=0)
            {
                const auto* mesh=frame.layers[i].unit->skinned->mesh.get();const auto* key=mesh;
                if(mergeEffect(frame.layers[i]))
                {
                    auto known=knownMaterials.find(mesh);
                    if(known!=knownMaterials.end())key=known->second;
                    else
                    {
                        auto equal=std::find_if(effectMaterials.begin(),effectMaterials.end(),[&](const GpuModels::Mesh* m){return mesh->atlasWidth==m->atlasWidth && mesh->atlasHeight==m->atlasHeight && mesh->atlas==m->atlas;});
                        if(equal!=effectMaterials.end())key=*equal;else effectMaterials.push_back(mesh);knownMaterials[mesh]=key;
                    }
                }
                materialKeys[i]=key;candidates.emplace_back(key,i);
            }
            auto before=[](const Candidate& a,const Candidate& b){if(a.first==b.first)return a.second<b.second;return std::less<const GpuModels::Mesh*>()(a.first,b.first);};
            std::sort(candidates.begin(),candidates.end(),before);
            Api& a=r.api;a.BindBuffer(0x88EC,0);a.ActiveTexture(TEX0);
            for(unsigned p=0;p<4 && used[p];++p)
            {
                auto& target=r.effectPages[p];if(!target.fbo){a.GenFramebuffers(1,&target.fbo);glGenTextures(1,&target.color);a.GenRenderbuffers(1,&target.depth);}
                a.BindFramebuffer(FBO,target.fbo);unsigned height=16;while(height<used[p])height*=2;
                bool allocated=target.width!=dimension || target.height<height;
                if(allocated)
                {
                    height=(std::max)(height,(std::min)(dimension,target.height));glBindTexture(GL_TEXTURE_2D,target.color);Parameters(GL_LINEAR);
                    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,dimension,height,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
                    a.FramebufferTexture2D(FBO,COLOR,GL_TEXTURE_2D,target.color,0);a.BindRenderbuffer(RBO,target.depth);
                    a.RenderbufferStorage(RBO,0x81A6,dimension,height);a.FramebufferRenderbuffer(FBO,DEPTH,RBO,target.depth);
                    target.width=dimension;target.height=height;++r.effectAtlasAllocations;
                }
                glDrawBuffer(COLOR);if(a.CheckFramebufferStatus(FBO)!=0x8CD5 || glGetError()!=GL_NO_ERROR)throw 1;
                glDisable(GL_SCISSOR_TEST);glDisable(GL_CULL_FACE);glDisable(GL_BLEND);glDisable(GL_ALPHA_TEST);glDisable(GL_STENCIL_TEST);
                glDisable(GL_COLOR_LOGIC_OP);glDisable(GL_DITHER);glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
                glEnable(GL_DEPTH_TEST);glDepthFunc(GL_LEQUAL);glDepthMask(GL_TRUE);glDepthRange(0,1);glClearColor(0,0,0,0);glClearDepth(1);
                bool cache=ModernEffectCapture();
#ifdef TADR_MODEL_TEST
                cache=cache && !g_testNoTileCache;
#endif
                std::vector<Renderer::TileStamp> nextStamps;
                size_t entries=cache?(std::min)(size_t(4096),static_cast<size_t>(std::count_if(r.effectTiles.begin()+first,r.effectTiles.end(),[&](const Renderer::EffectTile& tile){return tile.page==static_cast<int>(p);}))):0;
                try{nextStamps.reserve(entries);}catch(...){cache=false;entries=0;}
                size_t stampBytes=nextStamps.capacity()*sizeof(Renderer::TileStamp);bool stampAvailable=true;
                // Reuse only exact local render inputs at the same page slot.
                // New tiles never overlap one another, so clearing a miss cannot
                // damage a hit even when the shelf layout changes this frame.
                size_t slot=0;unsigned pageHits=0,pageMisses=0;
                for(size_t i=first;i<r.effectTiles.size();++i)
                {
                    const auto& tile=r.effectTiles[i];if(tile.page!=static_cast<int>(p))continue;
                    Renderer::TileStamp stamp;bool stamped=false;
                    if(cache && stampAvailable && slot<entries)try
                    {
                        stamped=ModelTileStamp(*frame.layers[i].unit,tile,stamp);
                        // The frame/GPU geometry cache already owns any live mesh.
                        // Weak identities prevent address reuse without pinning its CPU payload.
                        if(stamped && stampBytes+stamp.ownedBytes>4*1024*1024)stamped=false;
                    }catch(...){stamped=false;stampAvailable=false;}
                    bool hit=stamped && !allocated && slot<target.stamps.size();
                    if(hit){const auto& old=target.stamps[slot];hit=old.tile.x==tile.x && old.tile.y==tile.y && old.tile.width==tile.width && old.tile.height==tile.height && SameModelInputs(old,stamp);}
                    if(hit){done[i]=1;++r.tileHits;++pageHits;}else{++r.tileMisses;++pageMisses;}
                    if(!stamped){stamp.bytes.clear();stamp.meshes.clear();stamp.ownedBytes=0;}else stampBytes+=stamp.ownedBytes;
                    if(slot<entries)nextStamps.push_back(std::move(stamp));++slot;
                }
                // Many changing effects should keep the old fast full-page
                // clear/batched draw, rather than paying hundreds of GL clears
                // to preserve a handful of static tiles.
                if(pageMisses>32 && pageHits<pageMisses*2)
                {
                    for(size_t i=first;i<r.effectTiles.size();++i)if(r.effectTiles[i].page==static_cast<int>(p))done[i]=0;
                    r.tileHits-=pageHits;r.tileMisses+=pageHits;pageHits=0;
                }
                if(allocated || !cache || !pageHits){glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);++r.tileClears;}
                else
                {
                    glEnable(GL_SCISSOR_TEST);
                    for(size_t i=first;i<r.effectTiles.size();++i){const auto& tile=r.effectTiles[i];if(tile.page==static_cast<int>(p) && !done[i]){glScissor(tile.x-1,tile.y-1,tile.width+2,tile.height+2);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);++r.tileClears;}}
                    glDisable(GL_SCISSOR_TEST);
                }
                for(size_t i=0;i<r.effectTiles.size();++i)
                {
                    const auto& tile=r.effectTiles[i];if(tile.page!=static_cast<int>(p) || done[i])continue;const HardwareFrameBridge::Unit& u=*frame.layers[i].unit;
                    auto instancable=[&](const Layer& layer)->bool{const auto& v=*layer.unit;const auto& m=*v.skinned;return !m.constructing && m.current.pieces.size()<=64 && v.attached.empty();};
                    bool group=instancable(frame.layers[i]);bool merged=mergeEffect(frame.layers[i]);
#ifdef TADR_MODEL_TEST
                    group=group && !g_testR20Submission;
#endif
                    if(group)
                    {
                        std::vector<GpuModels::InstanceDraw> draws;std::vector<size_t> indices;draws.reserve(32);indices.reserve(32);
                        for(auto candidate=std::lower_bound(candidates.begin(),candidates.end(),Candidate(materialKeys[i],i),before);candidate!=candidates.end() && candidate->first==materialKeys[i] && draws.size()<(std::min)(32u,128u/static_cast<unsigned>(u.skinned->current.pieces.size()));++candidate)
                        {
                            size_t j=candidate->second;
                            if(done[j] || r.effectTiles[j].page!=static_cast<int>(p) || !instancable(frame.layers[j]))continue;const auto& v=*frame.layers[j].unit;const auto& t=r.effectTiles[j];
                            if(mergeEffect(frame.layers[j])!=merged || (!merged && v.skinned->mesh!=u.skinned->mesh) || v.key!=u.key || v.heightBias!=u.heightBias || memcmp(v.palette,u.palette,1024))continue;
                            const auto& a=*u.skinned;const auto& b=*v.skinned;
                            if(a.lit!=b.lit || a.shadow!=b.shadow || a.waterMode!=b.waterMode || a.waterCut!=b.waterCut || a.digCut!=b.digCut || a.shadeScale!=b.shadeScale || a.zeroShade!=b.zeroShade || memcmp(&a.sun,&b.sun,sizeof(a.sun)) || (a.lit && u.shade!=v.shade && u.Shade()!=v.Shade()) || (a.waterMode==2 && a.water!=b.water))continue;
                            GpuModels::InstanceDraw d;d.instance=v.skinned.get();d.width=t.crop.right-t.crop.left;d.height=t.crop.bottom-t.crop.top;d.hotX=v.hotX-t.crop.left;d.hotY=v.hotY-t.crop.top;d.x=t.x;d.y=t.y;d.scale=t.scale;d.scaleY=t.scaleY;d.key=v.key;d.heightBias=v.heightBias;d.palette=v.palette;d.shade=&v.Shade();draws.push_back(d);indices.push_back(j);
                        }
                        glViewport(0,0,target.width,target.height);
                        if(merged?GpuModels::DrawEffects(draws,target.width,target.height):GpuModels::DrawInstances(draws,target.width,target.height)){for(size_t j:indices)done[j]=1;r.unitRenders+=static_cast<unsigned>(draws.size());continue;}
                    }
                    glViewport(tile.x,tile.y,tile.width,tile.height);
                    glMatrixMode(GL_PROJECTION);glLoadIdentity();glOrtho(0,tile.crop.right-tile.crop.left,0,tile.crop.bottom-tile.crop.top,-8192,8192);glMatrixMode(GL_MODELVIEW);glLoadIdentity();
                    if(!DrawModels(u,tile.crop.right-tile.crop.left,tile.crop.bottom-tile.crop.top,u.hotX-tile.crop.left,u.hotY-tile.crop.top,{},0,tile.scale,tile.scaleY))throw 1;++r.unitRenders;
                }
                ++r.effectAtlasPages;
                target.stamps.swap(nextStamps);
            }
            r.tileStampBytes=0;for(const auto& page:r.effectPages){r.tileStampBytes+=page.stamps.capacity()*sizeof(Renderer::TileStamp);for(const auto& stamp:page.stamps)r.tileStampBytes+=stamp.ownedBytes;}
            GpuModels::FinishBatchDraw();return true;
        }
        catch(...)
        {
            GpuModels::FinishBatchDraw();r.effectAtlasDisabled=true;r.effectTiles.clear();r.effectAtlasModels=r.effectAtlasPages=0;for(auto& page:r.effectPages)page.stamps.clear();
            while(glGetError()!=GL_NO_ERROR){}
            Log("EFFECT-ATLAS disabled=allocation/render legacyScratch=retained");return false;
        }
    }
    Renderer::CachedImage* LayerImage(Renderer& r,const Layer& layer,State& state,bool prepared=false)
    {
        bool skeletal=prepared && !!layer.unit->skinned;
        unsigned bucket=0,extent=(std::max)(layer.unit->width,layer.unit->height);
        while(bucket<3 && extent>(64u<<bucket))++bucket;
#ifdef TADR_MODEL_TEST
        if(g_testSingleScratch)bucket=3;
#endif
        bool shadow=skeletal && layer.unit->skinned->shadow;
        auto& image=skeletal ? (shadow?(extent>512?r.shadowLargeScratch:r.shadowScratch[bucket]):(extent>512?r.skeletalLargeScratch:r.skeletalScratch[bucket])) : r.images[layer.identity];image.seen=++r.imageClock;
        if(!image.fbo)
        {
            r.api.GenFramebuffers(1,&image.fbo);glGenTextures(1,&image.color);r.api.GenRenderbuffers(1,&image.depth);
            glGenTextures(1,&image.background);glGenTextures(1,&image.mask);glGenTextures(1,&image.reference);
        }
        std::shared_ptr<Renderer::TileStamp> reuse;
        if(skeletal && extent>512 && ModernEffectCapture()
#ifdef TADR_MODEL_TEST
            && !g_testNoTileCache
#endif
        )try
        {
            reuse=std::make_shared<Renderer::TileStamp>();Renderer::EffectTile tile;tile.width=layer.unit->width;tile.height=layer.unit->height;tile.crop={0,0,static_cast<LONG>(tile.width),static_cast<LONG>(tile.height)};tile.scale=layer.unit->rasterScale;tile.scaleY=layer.unit->rasterScaleY?layer.unit->rasterScaleY:tile.scale;
            if(!ModelTileStamp(*layer.unit,tile,*reuse))reuse.reset();
            if(reuse && image.reuseStamp && SameModelInputs(*image.reuseStamp,*reuse))return &image;
        }catch(...){reuse.reset();}
        image.reuseStamp.reset();
        auto savedFbo=r.fbo,savedColor=r.color,savedDepth=r.depth,savedReference=r.reference;
        auto savedWidth=r.width,savedHeight=r.height,savedScale=r.scale,savedScaleY=r.scaleY;auto savedSerial=r.serial;
        unsigned priorWidth=image.width,priorHeight=image.height;
        size_t oldBytes=static_cast<size_t>(image.width)*image.height*102;
        r.fbo=image.fbo;r.color=image.color;r.depth=image.depth;r.reference=image.reference;r.width=image.width;r.height=image.height;r.scale=image.scale;r.scaleY=image.scaleY;r.serial=image.serial;
        bool savedScratch=r.scratchTarget;r.scratchTarget=skeletal;
        bool good=PrepareUnit(r,*layer.unit,layer.serial,state);
        if(good)image.reuseStamp=std::move(reuse);
        r.scratchTarget=savedScratch;
        image.width=r.width;image.height=r.height;image.scale=r.scale;image.scaleY=r.scaleY;image.serial=r.serial;
        r.fbo=savedFbo;r.color=savedColor;r.depth=savedDepth;r.reference=savedReference;r.width=savedWidth;r.height=savedHeight;r.scale=savedScale;r.scaleY=savedScaleY;r.serial=savedSerial;
        size_t newBytes=static_cast<size_t>(image.width)*image.height*102;
        if(!skeletal)r.imageBytes=r.imageBytes-oldBytes+newBytes;
        if(image.width!=priorWidth || image.height!=priorHeight)
        {
            r.api.ActiveTexture(TEX0);
            glBindTexture(GL_TEXTURE_2D,image.background);Parameters();
            glTexImage2D(GL_TEXTURE_2D,0,GL_LUMINANCE8,image.width,image.height,0,GL_LUMINANCE,GL_UNSIGNED_BYTE,nullptr);
            glBindTexture(GL_TEXTURE_2D,image.mask);Parameters();
            glTexImage2D(GL_TEXTURE_2D,0,GL_LUMINANCE8,image.width,image.height,0,GL_LUMINANCE,GL_UNSIGNED_BYTE,nullptr);
        }
        if(skeletal)return good ? &image : nullptr;
        while(r.images.size()>2048 || r.imageBytes>128*1024*1024)
        {
            auto oldest=r.images.end();
            for(auto i=r.images.begin();i!=r.images.end();++i)
                if(i->first!=layer.identity && (oldest==r.images.end() || i->second.seen<oldest->second.seen))oldest=i;
            if(oldest==r.images.end())break;
            auto& value=oldest->second;
            r.imageBytes-=static_cast<size_t>(value.width)*value.height*102;
            r.api.DeleteFramebuffers(1,&value.fbo);r.api.DeleteRenderbuffers(1,&value.depth);
            GLuint names[]={value.color,value.background,value.mask,value.reference};glDeleteTextures(4,names);r.images.erase(oldest);
        }
        return good ? &image : nullptr;
    }
#ifdef TADR_MODEL_TEST
    FILE* g_testBaseExport=nullptr;

    bool ExportTopDownColor(FILE* file,unsigned width,unsigned height)
    {
        // Convert GL's bottom-up readback to the frame's row order.
        std::vector<BYTE> pixels(static_cast<size_t>(width)*height*4);
        glReadPixels(0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
        if(glGetError()!=GL_NO_ERROR)return false;
        const size_t row=static_cast<size_t>(width)*4;
        for(unsigned y=height;y>0;--y)
            if(fwrite(pixels.data()+(y-1)*row,1,row,file)!=row)return false;
        return true;
    }

    bool ExportIndexedBase(const WorldFrame& frame,unsigned width,unsigned height)
    {
        const unsigned sizes[]={frame.width,frame.height,width,height};
        FILE* file=g_testBaseExport;
        return fwrite("TDRBASE1",1,8,file)==8 && fwrite(sizes,sizeof(unsigned),4,file)==4 &&
            fwrite(FramePalette(frame),sizeof(DWORD),256,file)==256 &&
            fwrite(frame.indices.data(),1,frame.indices.size(),file)==frame.indices.size() &&
            ExportTopDownColor(file,width,height);
    }

    bool ExportSelectionLine(const Layer& layer,const std::array<float,4>& endpoints,bool aa,bool masked,Renderer& r)
    {
        FILE* file=g_testOverlayExport;
        const auto& unit=*layer.unit;
        const unsigned kind=0;
        const int rect[]={int(layer.rect.left),int(layer.rect.top),int(unit.width),int(unit.height)};
        const DWORD options[]={LineColorRgba(layer),aa,masked};
        if(fwrite(&kind,sizeof(kind),1,file)!=1 || fwrite(rect,sizeof(int),4,file)!=4 || fwrite(endpoints.data(),sizeof(float),4,file)!=4 ||
            fwrite(options,sizeof(DWORD),3,file)!=3)
            return false;
        const size_t area=static_cast<size_t>(unit.width)*unit.height;
        return !masked || fwrite(MaskUpload(r,layer.mask,unit.width,unit.height),1,area,file)==area;
    }

    bool ExportWorldTile(const Layer& layer,Renderer& r,float x,float y,float travelX,float travelY,
        unsigned scale,unsigned scaleY,bool clipTravel,bool masked)
    {
        const auto& root=*layer.unit;
        if(!root.skinned || !root.stockRGBA.empty())
        {
            printf("Native fixture: missing skinned tile or stock-surface reference needs a port\n");
            return false;
        }
        struct Input {const HardwareFrameBridge::Unit* unit;UnitPose::Vec3 origin;};
        std::vector<Input> inputs;
        auto collect=[&](auto&& self,const HardwareFrameBridge::Unit& unit,UnitPose::Vec3 origin,unsigned depth)->bool
        {
            if(!unit.skinned || depth>=16 || inputs.size()>=256)return false;
            inputs.push_back({&unit,origin});
            for(const auto& child:unit.attached)
            {
                const UnitPose::Vec3 next={origin.x+child.offset.x,origin.y+child.offset.y,origin.z+child.offset.z};
                if(!child.unit || !self(self,*child.unit,next,depth+1))return false;
            }
            return true;
        };
        if(!collect(collect,root,{},0))return false;
        FILE* file=g_testOverlayExport;
        const unsigned kind=4;
        const int rect[]={0,0,int(root.width),int(root.height)};
        const float placement[]={x,y,travelX,travelY,root.opacity};
        const unsigned options[]={masked,clipTravel,unsigned(inputs.size())};
        if(fwrite(&kind,sizeof(kind),1,file)!=1 || fwrite(rect,sizeof(int),4,file)!=4 ||
            fwrite(placement,sizeof(float),5,file)!=5 || fwrite(options,sizeof(unsigned),3,file)!=3)
            return false;
        for(const auto& part:inputs)
        {
            const auto& unit=*part.unit;
            if(!GpuModels::ExportTileInputs(file,*unit.skinned,root.width,root.height,root.hotX,root.hotY,
                    unit.key,unit.heightBias,unit.palette,unit.Shade(),scale,scaleY,part.origin))
                return false;
        }
        const size_t area=static_cast<size_t>(root.width)*root.height;
        return !masked || fwrite(MaskUpload(r,layer.mask,root.width,root.height),1,area,file)==area;
    }
#endif
    bool DrawWorld(Renderer& r,const WorldFrame& frame,State& state)
    {
        if(!frame.unit || !frame.width || !frame.height || frame.indices.size()!=static_cast<size_t>(frame.width)*frame.height ||
            frame.mask.size()!=static_cast<size_t>(frame.unit->width)*frame.unit->height || (!frame.cpuSkipped && frame.background.size()!=frame.mask.size()))return false;
        GLint viewport[4];glGetIntegerv(GL_VIEWPORT,viewport);
        if(viewport[2]<1 || viewport[3]<1)return false;
        if(!r.ready && !Initialize(r)){r.failed=true;Log("fallback=world shader initialization");return false;}
        r.atlasUploadCalls=r.atlasUploadBytes=r.maskUploadBytes=r.maskUploadSkips=r.maskUploadCalls=0;r.atlasUploadMs=r.maskUploadMs=r.scratchAllocationMs=0;r.tileHits=r.tileMisses=r.tileClears=0;
        r.baseUploadBytes=r.baseCheckBytes=r.baseSourcePixels=0;r.baseUploadCalls=r.baseSourceDraws=r.baseRectCount=0;r.baseFullUpload=false;
        LARGE_INTEGER phase;QueryPerformanceCounter(&phase);
        BeginTiming(r,frame.serial,state,frame.frame);
        unsigned priorInstanceDraws=0,priorInstances=0,priorEffectDraws=0,priorEffects=0;GpuModels::InstanceStatistics(priorInstanceDraws,priorInstances);GpuModels::EffectStatistics(priorEffectDraws,priorEffects);
        bool direct=!!frame.unit->skinned;
        unsigned outputWidth=direct?static_cast<unsigned>(viewport[2]):frame.width;
        unsigned outputHeight=direct?static_cast<unsigned>(viewport[3]):frame.height;
        Api& a=r.api;a.BindBuffer(0x88EC,0);a.ActiveTexture(TEX0);
        glPixelStorei(GL_UNPACK_ALIGNMENT,1);glPixelStorei(GL_UNPACK_ROW_LENGTH,0);glPixelStorei(GL_UNPACK_SKIP_ROWS,0);glPixelStorei(GL_UNPACK_SKIP_PIXELS,0);
        a.BindFramebuffer(FBO,r.worldFbo);glDrawBuffer(COLOR);
        if(r.worldWidth!=outputWidth || r.worldHeight!=outputHeight || r.sourceWidth!=frame.width || r.sourceHeight!=frame.height)
        {
            glBindTexture(GL_TEXTURE_2D,r.worldColor);Parameters(GL_LINEAR);
            glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,outputWidth,outputHeight,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
            a.FramebufferTexture2D(FBO,COLOR,GL_TEXTURE_2D,r.worldColor,0);
            glBindTexture(GL_TEXTURE_2D,r.worldIndices);Parameters();
            glTexImage2D(GL_TEXTURE_2D,0,GL_LUMINANCE8,frame.width,frame.height,0,GL_LUMINANCE,GL_UNSIGNED_BYTE,nullptr);
            if(!r.sourceFbo){a.GenFramebuffers(1,&r.sourceFbo);glGenTextures(1,&r.sourceColor);}
            a.BindFramebuffer(FBO,r.sourceFbo);glBindTexture(GL_TEXTURE_2D,r.sourceColor);Parameters(GL_LINEAR);
            glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,frame.width,frame.height,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
            a.FramebufferTexture2D(FBO,COLOR,GL_TEXTURE_2D,r.sourceColor,0);
            r.worldWidth=outputWidth;r.worldHeight=outputHeight;r.sourceWidth=frame.width;r.sourceHeight=frame.height;r.worldFrame=~frame.frame;
            r.baseIndexValid=false;r.sourceBaseValid=false;
        }
        a.BindFramebuffer(FBO,direct?r.sourceFbo:r.worldFbo);
        if(a.CheckFramebufferStatus(FBO)!=0x8CD5)return false;
        glDisable(GL_SCISSOR_TEST);glDisable(GL_CULL_FACE);glDisable(GL_DEPTH_TEST);glDisable(GL_ALPHA_TEST);glDisable(GL_STENCIL_TEST);
        glDisable(GL_COLOR_LOGIC_OP);glDisable(GL_DITHER);glDisable(GL_BLEND);glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);glDepthMask(GL_FALSE);
        glViewport(0,0,frame.width,frame.height);glMatrixMode(GL_PROJECTION);glLoadIdentity();glOrtho(0,frame.width,0,frame.height,-1,1);
        glMatrixMode(GL_MODELVIEW);glLoadIdentity();
        for(int i=0;i<3;++i){a.ActiveTexture(TEX0+i);glDisable(GL_TEXTURE_2D);}
        a.ActiveTexture(TEX0);
        bool baseChanged=false;
        if(r.worldFrame!=frame.frame){UploadBaseIndices(r,frame,baseChanged);r.worldFrame=frame.frame;}
        const DWORD* basePal=FramePalette(frame);
        UploadBasePalette(r,basePal);
        bool samePalette=!memcmp(r.sourcePalette.data(),basePal,1024);
#ifdef TADR_MODEL_TEST
        if(g_testFullBaseUpload)r.sourceBaseValid=false;
#endif
        if(!direct || !r.sourceBaseValid || baseChanged || !samePalette)
        {
            bool partial=direct && r.sourceBaseValid && samePalette && baseChanged && !r.baseFullUpload && r.baseRectCount;
            a.ActiveTexture(TEX0);a.UseProgram(r.indexProgram);a.Uniform1f(a.GetUniformLocation(r.indexProgram,"masked"),0);glBindTexture(GL_TEXTURE_2D,r.worldIndices);
            if(partial)
            {
                glEnable(GL_SCISSOR_TEST);
                for(unsigned n=0;n<r.baseRectCount;++n){const RECT& d=r.baseRects[n];glScissor(d.left,frame.height-d.bottom,d.right-d.left,d.bottom-d.top);Quad(0,0,static_cast<float>(frame.width),static_cast<float>(frame.height),true);++r.baseSourceDraws;r.baseSourcePixels+=size_t(d.right-d.left)*(d.bottom-d.top);}
                glDisable(GL_SCISSOR_TEST);
            }
            else{Quad(0,0,static_cast<float>(frame.width),static_cast<float>(frame.height),true);++r.baseSourceDraws;r.baseSourcePixels+=size_t(frame.width)*frame.height;}
            r.sourceBaseValid=direct;memcpy(r.sourcePalette.data(),basePal,1024);
        }
        a.ActiveTexture(TEX0);
        if(direct)
        {
            // Scale the original terrain/UI once. Native units are then drawn
            // directly on the display-sized target, never reduced to this grid.
            a.BindFramebuffer(FBO,r.worldFbo);glViewport(0,0,outputWidth,outputHeight);
            int scaleFilter=0;
#ifdef TADR_MODEL_TEST
            scaleFilter=g_testScaleFilter;
#elif HARDWARE_RENDERER_ENABLE
            scaleFilter=TDrawDisplayScaleFilter();
#endif
            a.UseProgram(r.scaleProgram);a.Uniform2f(a.GetUniformLocation(r.scaleProgram,"size"),static_cast<float>(frame.width),static_cast<float>(frame.height));
            a.Uniform2f(a.GetUniformLocation(r.scaleProgram,"outputSize"),static_cast<float>(outputWidth),static_cast<float>(outputHeight));
            a.Uniform1i(a.GetUniformLocation(r.scaleProgram,"filterMode"),scaleFilter);
            glBindTexture(GL_TEXTURE_2D,r.sourceColor);Quad(0,0,static_cast<float>(frame.width),static_cast<float>(frame.height));
        }
#ifdef TADR_MODEL_TEST
        if(g_testBaseExport)
        {
            if(!ExportIndexedBase(frame,outputWidth,outputHeight))return false;
            if(!g_testOverlayExport)return true;
        }
#endif
        struct BatchGuard {bool active;explicit BatchGuard(bool allowed):active(allowed && GpuModels::BeginBatch()){}~BatchGuard(){if(active)GpuModels::EndBatch();}} batch(frame.backgroundPrepared);
        bool localTravel=batch.active;
#ifdef TADR_MODEL_TEST
        localTravel=localTravel && !g_testRasterTravel;
#endif
        GpuModels::LocalTiles(localTravel);
        r.localTravel=localTravel;
        r.motionCopyX=r.motionCopyY=0;
        // Track anchors precede the engine's final translated copy (shake and
        // edge clipping). Derive that translation once from an admitted root,
        // so its shadow and selection outline use the same display grid too.
        auto copyMotion=[&](const Layer& layer)->bool
        {
            if(!layer.counted || !layer.unit || !layer.unit->skinned || layer.unit->skinned->shadow)return false;
            const auto& motion=layer.unit->skinned->motion;if(!motion || !motion->displayGrid)return false;
            r.motionCopyX=layer.rect.left+layer.unit->hotX-motion->anchorX;r.motionCopyY=layer.rect.top+layer.unit->hotY-motion->anchorY;return true;
        };
        if(frame.layers.empty())copyMotion(frame);else for(const auto& layer:frame.layers)if(copyMotion(layer))break;
        size_t count=frame.layers.empty() ? 1 : frame.layers.size();
        r.spriteDraws=r.atlasDraws=r.atlasQuads=r.atlasMaskQuads=r.effectAtlasQuads=r.atlasLineQuads=0;r.effectAtlasModels=r.effectAtlasPages=r.modelAtlasChunks=0;r.modelAtlasEnd=0;r.nanoDraws=r.nanoRenderedPoints=0;
        r.baseCpuMs=Since(phase);QueryPerformanceCounter(&phase);
        PrepareModelCrops(r,frame,outputWidth,outputHeight);r.boundsCpuMs=Since(phase);QueryPerformanceCounter(&phase);
        bool atlasReady=PrepareSpriteAtlas(r,frame);r.spritePrepCpuMs=Since(phase);QueryPerformanceCounter(&phase);
        bool effectsReady=atlasReady && PrepareModelAtlasChunk(r,frame,0);r.modelPrepCpuMs=Since(phase);QueryPerformanceCounter(&phase);
        r.atlasOriginalPixels=r.atlasRasterPixels=0;
        bool spritesActive=false;
        for(size_t i=0;i<count;++i)
        {
            const Layer& layer=frame.layers.empty() ? static_cast<const Layer&>(frame) : frame.layers[i];
            if(!layer.draw || (atlasReady && r.atlasEligible[i]==2))continue;
            if(effectsReady && i>=r.modelAtlasEnd && AtlasModel(r,layer) && r.atlasEligible[i]==1)effectsReady=PrepareModelAtlasChunk(r,frame,i);
            if(layer.sprite || (atlasReady && layer.lineColor>=0 && r.atlasEligible[i]) || (atlasReady && i<r.effectTiles.size() && r.effectTiles[i].page>=0 && r.atlasEligible[i]))
            {
                if(atlasReady && r.atlasEligible[i]==2)continue;
                if(atlasReady && r.atlasEligible[i]){if(!DrawSpriteAtlasRun(r,frame,i,outputWidth,outputHeight))return false;spritesActive=false;}
                else {if(!DrawSprite(r,layer,frame.width,frame.height,outputWidth,outputHeight,!spritesActive))return false;spritesActive=true;}continue;
            }
            spritesActive=false;
            if(layer.lineColor>=0)
            {
                a.BindFramebuffer(FBO,r.worldFbo);glViewport(0,0,outputWidth,outputHeight);glDrawBuffer(COLOR);glDisable(GL_DEPTH_TEST);glDepthMask(GL_FALSE);glEnable(GL_BLEND);a.BlendEquation(0x8006);glBlendFunc(GL_ONE,GL_ONE_MINUS_SRC_ALPHA);
                glMatrixMode(GL_PROJECTION);glLoadIdentity();glOrtho(0,frame.width,0,frame.height,-1,1);glMatrixMode(GL_MODELVIEW);glLoadIdentity();a.UseProgram(r.lineProgram);
                bool masked=MaskHasZero(layer.mask);
                if(masked){a.ActiveTexture(TEX0+2);glBindTexture(GL_TEXTURE_2D,r.spriteMask);Parameters();glTexImage2D(GL_TEXTURE_2D,0,GL_LUMINANCE8,layer.unit->width,layer.unit->height,0,GL_LUMINANCE,GL_UNSIGNED_BYTE,MaskUpload(r,layer.mask,layer.unit->width,layer.unit->height));}
                auto loc=[&](const char* name){return a.GetUniformLocation(r.lineProgram,name);};
                const bool aa=layer.unit->rasterScale>1 || layer.unit->rasterScaleY>1;
                a.Uniform1i(loc("ownership"),2);a.Uniform1i(loc("masked"),masked?1:0);a.Uniform1i(loc("aa"),aa);
                a.Uniform2f(loc("size"),static_cast<float>(layer.unit->width),static_cast<float>(layer.unit->height));a.Uniform2f(loc("origin"),static_cast<float>(layer.rect.left),static_cast<float>(layer.rect.top));
                auto motion=ComposedLineMotion(r,layer,frame.width,frame.height,outputWidth,outputHeight);
                const std::array<float,4> endpoints={layer.lineX0+.5f+layer.lineFractions[0]+motion.x,layer.lineY0+.5f+layer.lineFractions[1]+motion.y,
                    layer.lineX1+.5f+layer.lineFractions[2]+motion.x,layer.lineY1+.5f+layer.lineFractions[3]+motion.y};
                a.Uniform2f(loc("start"),endpoints[0],endpoints[1]);a.Uniform2f(loc("finish"),endpoints[2],endpoints[3]);
#ifdef TADR_MODEL_TEST
                if(g_testOverlayExport && !ExportSelectionLine(layer,endpoints,aa,masked,r))return false;
#endif
                const DWORD rgba=LineColorRgba(layer);const BYTE* c=reinterpret_cast<const BYTE*>(&rgba);glColor4f(c[0]/255.f,c[1]/255.f,c[2]/255.f,1);
                Quad(static_cast<float>(layer.rect.left),static_cast<float>(frame.height)-layer.rect.bottom,static_cast<float>(layer.unit->width),static_cast<float>(layer.unit->height),true);continue;
            }
            if(layer.nano>=0)
            {
#ifdef TADR_MODEL_TEST
                if(g_testExportWorld){printf("Native fixture: hardware nanolathe needs a port\n");return false;}
#endif
                a.BindFramebuffer(FBO,r.worldFbo);glDrawBuffer(COLOR);glViewport(0,0,outputWidth,outputHeight);
                glDisable(GL_DEPTH_TEST);glDepthMask(GL_FALSE);glEnable(GL_BLEND);a.BlendEquation(0x8006);glBlendFunc(GL_ONE,GL_ONE_MINUS_SRC_ALPHA);
                glMatrixMode(GL_PROJECTION);glLoadIdentity();glOrtho(0,frame.width,0,frame.height,-1,1);glMatrixMode(GL_MODELVIEW);glLoadIdentity();a.UseProgram(r.nanoProgram);
                size_t runPoints=0;
                for(size_t j=i;j<count;++j){const Layer& l=frame.layers.empty()?static_cast<const Layer&>(frame):frame.layers[j];if(l.nano<0)break;if(l.draw)runPoints+=l.nanoPoints.empty()?1:l.nanoPoints.size();}
                // Stream long runs; small runs cost less than buffer setup and
                // retain the existing immediate path with identical pixels.
                bool arrays=runPoints>=512;
#ifdef TADR_MODEL_TEST
                arrays=arrays && !g_testNanoImmediate;
#endif
                GLint previousArrayBuffer=0,previousVao=0,previousClientTexture=0;
                auto flush=[&]()
                {
                    if(r.nanoVertices.empty())return;
                    a.BufferData(0x8892,static_cast<ptrdiff_t>(r.nanoVertices.size()*sizeof(Renderer::NanoVertex)),r.nanoVertices.data(),0x88E0);
                    glInterleavedArrays(GL_T2F_C4UB_V3F,0,nullptr);
                    glDrawArrays(GL_QUADS,0,static_cast<GLsizei>(r.nanoVertices.size()));
                    ++r.nanoDraws;r.nanoVertices.clear();
                };
                if(arrays)
                {
                    glGetIntegerv(0x8894,&previousArrayBuffer);glGetIntegerv(0x85B5,&previousVao);glGetIntegerv(0x84E1,&previousClientTexture);
                    if(!r.nanoVao)a.GenVertexArrays(1,&r.nanoVao);if(!r.nanoBuffer)a.GenBuffers(1,&r.nanoBuffer);
                    a.BindVertexArray(r.nanoVao);a.ClientActiveTexture(TEX0);a.BindBuffer(0x8892,r.nanoBuffer);
                    r.nanoVertices.clear();if(r.nanoVertices.capacity()<16384)r.nanoVertices.reserve(16384);
                }
                else glBegin(GL_QUADS);
                for(size_t j=i;j<count;++j)
                {
                    const Layer& point=frame.layers.empty()?static_cast<const Layer&>(frame):frame.layers[j];if(point.nano<0)break;i=j;
                    if(!point.draw)continue;
                    auto dot=[&](int px,int py,BYTE tint,unsigned bits)
                    {
                        if(!bits)return;const BYTE* color=reinterpret_cast<const BYTE*>(&point.unit->palette[tint]);
                        float x=static_cast<float>(px),y=static_cast<float>(static_cast<LONG>(frame.height)-py-2);
                        ++r.nanoRenderedPoints;
                        if(arrays)
                        {
                            const BYTE alpha=static_cast<BYTE>(bits*17);
                            r.nanoVertices.push_back({0,1,color[0],color[1],color[2],alpha,x,y,0});
                            r.nanoVertices.push_back({1,1,color[0],color[1],color[2],alpha,x+2,y,0});
                            r.nanoVertices.push_back({1,0,color[0],color[1],color[2],alpha,x+2,y+2,0});
                            r.nanoVertices.push_back({0,0,color[0],color[1],color[2],alpha,x,y+2,0});
                            if(r.nanoVertices.size()==16384)flush();
                        }
                        else
                        {
                            glColor4f(color[0]/255.f,color[1]/255.f,color[2]/255.f,bits/15.f);
                            glTexCoord2f(0,1);glVertex2f(x,y);glTexCoord2f(1,1);glVertex2f(x+2,y);glTexCoord2f(1,0);glVertex2f(x+2,y+2);glTexCoord2f(0,0);glVertex2f(x,y+2);
                        }
                    };
                    if(point.nanoPoints.empty()){if(point.mask.size()!=4)continue;unsigned bits=0;for(unsigned bit=0;bit<4;++bit)if(point.mask[bit])bits|=1u<<bit;dot(point.rect.left,point.rect.top,static_cast<BYTE>(point.nano),bits);}
                    else for(const auto& p:point.nanoPoints)
                    {
                        unsigned bits=0;for(unsigned bit=0;bit<4;++bit)if(p.bits&(1u<<bit)){int x=p.x+(bit&1),y=p.y+(bit>>1);if(x>=0 && y>=0 && x<static_cast<int>(point.unit->width) && y<static_cast<int>(point.unit->height) && point.mask[static_cast<size_t>(y)*point.unit->width+x])bits|=1u<<bit;}
                        dot(point.rect.left+p.x,point.rect.top+p.y,p.color,bits);
                    }
                }
                if(arrays){flush();a.BindVertexArray(previousVao);a.BindBuffer(0x8892,previousArrayBuffer);a.ClientActiveTexture(previousClientTexture);}
                else glEnd();continue;
            }
            if(!layer.unit || layer.mask.size()!=static_cast<size_t>(layer.unit->width)*layer.unit->height || (!layer.cpuSkipped && layer.background.size()!=layer.mask.size()))return false;
            const Renderer::EffectTile* effect=effectsReady && i<r.effectTiles.size() && r.effectTiles[i].page>=0?&r.effectTiles[i]:nullptr;
            Renderer::CachedImage* cached=nullptr;
            if(effect){}
            else if(!frame.layers.empty()){cached=LayerImage(r,layer,state,frame.backgroundPrepared);if(!cached)return false;}
            else if(!PrepareUnit(r,*layer.unit,layer.serial,state))return false;
            GLuint background=cached ? cached->background : r.background,mask=cached ? cached->mask : r.mask;
            if(!frame.backgroundPrepared)
            {
                a.ActiveTexture(TEX0);glBindTexture(GL_TEXTURE_2D,background);Parameters();
                if(cached)glTexSubImage2D(GL_TEXTURE_2D,0,0,0,layer.unit->width,layer.unit->height,GL_LUMINANCE,GL_UNSIGNED_BYTE,layer.background.data());
                else glTexImage2D(GL_TEXTURE_2D,0,GL_LUMINANCE8,layer.unit->width,layer.unit->height,0,GL_LUMINANCE,GL_UNSIGNED_BYTE,layer.background.data());
            }
            a.ActiveTexture(TEX0+2);glBindTexture(GL_TEXTURE_2D,mask);Parameters();
            bool masked=MaskHasZero(layer.mask);
            if(masked)
            {if(cached)glTexSubImage2D(GL_TEXTURE_2D,0,0,0,layer.unit->width,layer.unit->height,GL_LUMINANCE,GL_UNSIGNED_BYTE,MaskUpload(r,layer.mask,layer.unit->width,layer.unit->height));
            else glTexImage2D(GL_TEXTURE_2D,0,GL_LUMINANCE8,layer.unit->width,layer.unit->height,0,GL_LUMINANCE,GL_UNSIGNED_BYTE,MaskUpload(r,layer.mask,layer.unit->width,layer.unit->height));}
            a.BindFramebuffer(FBO,r.worldFbo);glDrawBuffer(COLOR);glViewport(0,0,outputWidth,outputHeight);
            glDisable(GL_DEPTH_TEST);glDisable(GL_BLEND);glDepthMask(GL_FALSE);
            glMatrixMode(GL_PROJECTION);glLoadIdentity();glOrtho(0,frame.width,0,frame.height,-1,1);glMatrixMode(GL_MODELVIEW);glLoadIdentity();
            a.ActiveTexture(TEX0+1);glBindTexture(GL_TEXTURE_2D,r.palette);a.ActiveTexture(TEX0);
            a.UseProgram(r.indexProgram);a.Uniform1f(a.GetUniformLocation(r.indexProgram,"masked"),masked?1.f:0.f);
            float x=static_cast<float>(layer.rect.left),y=static_cast<float>(static_cast<LONG>(frame.height)-layer.rect.bottom);
            float w=static_cast<float>(layer.unit->width),h=static_cast<float>(layer.unit->height);
            float maskWidth=w,maskHeight=h,maskX=0,maskY=0;
            if(effect){maskX=static_cast<float>(effect->crop.left);maskY=static_cast<float>(effect->crop.top);x+=maskX;y=static_cast<float>(frame.height)-layer.rect.top-effect->crop.bottom;w=static_cast<float>(effect->crop.right-effect->crop.left);h=static_cast<float>(effect->crop.bottom-effect->crop.top);}
            if(!frame.backgroundPrepared){glBindTexture(GL_TEXTURE_2D,background);Quad(x,y,w,h,true);}
            if(localTravel && layer.unit->skinned){auto motion=ComposedMotion(r,*layer.unit->skinned,frame.width,frame.height,outputWidth,outputHeight);x+=motion.x;y-=motion.y;maskX+=motion.x;maskY+=motion.y;}
            unsigned actualScale=effect?effect->scale:cached?cached->scale:r.scale,actualScaleY=effect?effect->scaleY:cached?cached->scaleY:r.scaleY;
#ifdef TADR_MODEL_TEST
            if(g_testExportWorld && (!frame.backgroundPrepared || effect ||
                !ExportWorldTile(layer,r,x,frame.height-y-h,maskX,maskY,actualScale,actualScaleY,localTravel,masked)))
                return false;
#endif
            a.UseProgram(r.composite);a.Uniform1f(a.GetUniformLocation(r.composite,"travelClip"),localTravel && layer.unit->skinned?1.f:0.f);a.Uniform1f(a.GetUniformLocation(r.composite,"masked"),masked?1.f:0.f);a.Uniform2f(a.GetUniformLocation(r.composite,"size"),w*actualScale,h*actualScaleY);
            a.Uniform2f(a.GetUniformLocation(r.composite,"sourceScale"),layer.unit->skinned && cached ? w/cached->width:1.f,layer.unit->skinned && cached ? h/cached->height:1.f);
            a.Uniform2f(a.GetUniformLocation(r.composite,"maskDimensions"),maskWidth,maskHeight);a.Uniform2f(a.GetUniformLocation(r.composite,"maskOffset"),maskX,maskY);a.Uniform2f(a.GetUniformLocation(r.composite,"maskExtent"),w,h);
            float imageX=0,imageY=0,imageScaleX=layer.unit->skinned && cached?w/cached->width:1.f,imageScaleY=layer.unit->skinned && cached?h/cached->height:1.f;
            if(effect){const auto& page=r.effectPages[effect->page];imageX=static_cast<float>(effect->x)/page.width;imageY=static_cast<float>(effect->y)/page.height;imageScaleX=static_cast<float>(effect->width)/page.width;imageScaleY=static_cast<float>(effect->height)/page.height;}
            a.Uniform2f(a.GetUniformLocation(r.composite,"imageOffset"),imageX,imageY);a.Uniform2f(a.GetUniformLocation(r.composite,"imageScale"),imageScaleX,imageScaleY);
            a.Uniform1f(a.GetUniformLocation(r.composite,"highResolution"),layer.unit->skinned?1.f:0.f);
            a.Uniform1f(a.GetUniformLocation(r.composite,"hasReference"),layer.unit->stockRGBA.empty() ? 0.0f : 1.0f);
            a.Uniform1f(a.GetUniformLocation(r.composite,"opacity"),layer.unit->opacity);
            a.Uniform1f(a.GetUniformLocation(r.composite,"stockSurfaces"),layer.unit->stockSurfaces ? 1.0f : 0.0f);
            a.Uniform1f(a.GetUniformLocation(r.composite,"detail"),layer.unit->textureDetail);
            a.Uniform1f(a.GetUniformLocation(r.composite,"sharpen"),layer.unit->sharpen);
            a.ActiveTexture(TEX0+1);glBindTexture(GL_TEXTURE_2D,cached ? cached->reference : r.reference);a.ActiveTexture(TEX0);
            glBindTexture(GL_TEXTURE_2D,effect?r.effectPages[effect->page].color:cached ? cached->color : r.color);glEnable(GL_BLEND);a.BlendEquation(0x8006);glBlendFunc(GL_ONE,GL_ONE_MINUS_SRC_ALPHA);Quad(x,y,w,h,true);
        }
        r.orderedCpuMs=Since(phase);
        GpuModels::InstanceStatistics(r.instancedDraws,r.instancedModels);r.instancedDraws-=priorInstanceDraws;r.instancedModels-=priorInstances;GpuModels::EffectStatistics(r.mergedEffectDraws,r.mergedEffectModels);r.mergedEffectDraws-=priorEffectDraws;r.mergedEffectModels-=priorEffects;
        // Build the complete replacement in our private FBO first. Failures up
        // to this point leave the backend's already drawn frame untouched.
        if(batch.active){GpuModels::EndBatch();batch.active=false;}
        if(glGetError()!=GL_NO_ERROR)return false;
#ifdef TADR_MODEL_TEST
        if(g_testOverlayExport)return ExportTopDownColor(g_testOverlayExport,outputWidth,outputHeight);
#endif
        a.BindFramebuffer(FBO,state.fbo);glDrawBuffer(state.drawBuffer);glViewport(viewport[0],viewport[1],viewport[2],viewport[3]);
        glDisable(GL_BLEND);glMatrixMode(GL_PROJECTION);glLoadIdentity();glOrtho(0,viewport[2],0,viewport[3],-1,1);
        if(InterlockedCompareExchange(&g_backendTest,0,0)==1)
        {
            if(!r.testOutputFbo)
            {
                a.GenFramebuffers(1,&r.testOutputFbo);glGenTextures(1,&r.testOutputColor);
                glBindTexture(GL_TEXTURE_2D,r.testOutputColor);Parameters();
                glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,viewport[2],viewport[3],0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
                a.BindFramebuffer(FBO,r.testOutputFbo);
                a.FramebufferTexture2D(FBO,COLOR,GL_TEXTURE_2D,r.testOutputColor,0);
            }
            else a.BindFramebuffer(FBO,r.testOutputFbo);
            glDrawBuffer(COLOR);
            if(a.CheckFramebufferStatus(FBO)!=0x8CD5)return false;
        }
        a.UseProgram(r.scaleProgram);a.Uniform2f(a.GetUniformLocation(r.scaleProgram,"size"),static_cast<float>(outputWidth),static_cast<float>(outputHeight));
        a.Uniform2f(a.GetUniformLocation(r.scaleProgram,"outputSize"),static_cast<float>(outputWidth),static_cast<float>(outputHeight));
        a.Uniform1i(a.GetUniformLocation(r.scaleProgram,"filterMode"),0);
        glBindTexture(GL_TEXTURE_2D,r.worldColor);Quad(0,0,static_cast<float>(viewport[2]),static_cast<float>(viewport[3]),g_shaderInput);
        return glGetError()==GL_NO_ERROR;
    }
    bool ProtectedWorld(Renderer* r,const WorldFrame* frame,State* state)
    {
        bool good=false;
        __try{good=DrawWorld(*r,*frame,*state);}
        __finally{GpuModels::EndBatch();state->Restore();}
        return good;
    }
    bool PresentWorld(Renderer& r,const WorldFrame& frame)
    {
        HGLRC context=wglGetCurrentContext();if(!context)return false;
        if(r.context && r.context!=context)ResetRenderer(r);
        if(r.failed)return false;
        if(!r.ready && (
#ifdef TADR_MODEL_TEST
            g_testNoPresentationAPI ||
#endif
            !Load(r.api))){r.failed=true;Log("fallback=OpenGL presentation API unavailable");return false;}
        State state(r.api);return ProtectedWorld(&r,&frame,&state);
    }
    bool ProtectedDraw(Renderer* r,const HardwareFrameBridge::Unit* u,unsigned long long serial,bool panel,State* state)
    {
        bool good=false;
        __try { good=DrawPreview(*r,*u,serial,panel,*state); }
        __finally { state->Restore(); }
        return good;
    }
    bool Present(Renderer& r,const HardwareFrameBridge::Unit& u,unsigned long long serial,bool panel)
    {
        HGLRC context=wglGetCurrentContext();if(!context)return false;
        if(r.context && r.context!=context)ResetRenderer(r);
        if(r.failed)return false;
        if(!r.ready && !Load(r.api))return false;
        State state(r.api);return ProtectedDraw(&r,&u,serial,panel,&state);
    }
    TDrawDisplayConnect g_ownedConnect=nullptr;
    TDrawDisplayGetStatistics g_ownedGetStatistics=nullptr;
    bool g_ownedFrameComplete=false;
    bool VerifySimulationAudit()
    {
        if(!InterlockedCompareExchange(&g_simulationAuditReady,0,0))return false;
        std::shared_ptr<const PostSimulationScene::Packet> packet;
        AcquireSRWLockExclusive(&g_mailboxLock);
        packet.swap(g_simulationAudit);
        InterlockedExchange(&g_simulationAuditReady,0);
        ReleaseSRWLockExclusive(&g_mailboxLock);
        if(!packet)return false;
        try
        {
            std::vector<PostSimulationScene::Visit> predicted;
            const bool bounded=PostSimulationScene::DrawOrder(*packet,predicted);
            auto mismatch=std::mismatch(predicted.begin(),predicted.end(),packet->stockVisits.begin(),packet->stockVisits.end());
            const auto prefix=static_cast<unsigned>(mismatch.first-predicted.begin());
            const bool match=bounded && prefix==predicted.size() && prefix==packet->stockVisits.size();
            Log("POST-SIM-SCENE tick=%u hotUnits=%u predictedVisits=%u stockVisits=%u matchingPrefix=%u bounds=%u match=%u",
                packet->view.tick,static_cast<unsigned>(packet->hotUnits.size()),static_cast<unsigned>(predicted.size()),
                static_cast<unsigned>(packet->stockVisits.size()),prefix,bounded,match);
            return match;
        }
        catch(const std::bad_alloc&){Log("POST-SIM-SCENE audit=allocation-failed");return false;}
    }
    void OnSwap()
    {
        g_ownedFrameComplete=false;
#if HARDWARE_RENDERER_ENABLE && !defined(TADR_MODEL_TEST)
        static HMODULE boundProvider=nullptr;
        const HMODULE provider=OwnedBackend::ModelGlProvider();
        if(!provider || provider!=boundProvider)
        {
            const char* missing=nullptr;
            if(!provider || !ModelGl::Resolve(ModelGl::Core(),
                [&](const char* name){return GetProcAddress(provider,name);},missing))
            {
                static bool reported=false;
                if(!reported){Log("fallback=model GL provider lacks %s",missing?missing:"the selected OpenGL module");reported=true;}
                InterlockedExchange(&g_backendMode,-1);
                InterlockedExchange(&g_backendGood,0);
                InterlockedExchange(&g_forceCPU,1);
                g_skipSwap=(InterlockedCompareExchange(&g_displayOmitted,0,0)&1)!=0;
                return;
            }
            boundProvider=provider;
            Log("MODEL-GL bound selected provider=%p verifiedCoreExports=1",provider);
        }
#endif
        bool context=wglGetCurrentContext()!=nullptr;
        LONG epoch=InterlockedCompareExchange(&g_sessionEpoch,0,0);
        if(context && epoch!=g_renderEpoch)
        {
            ResetRenderer(g_renderer);g_renderEpoch=epoch;
            // Hook admission remains installed for the process. A new game may
            // retry a failed/lost old context, without rewriting the user's option.
            if(g_swapSlot || g_ownedConnect)InterlockedExchange(&g_armed,1);
            InterlockedExchange(&g_forceCPU,0);
        }
        if(context && g_renderer.context && g_renderer.context!=wglGetCurrentContext())ResetRenderer(g_renderer);
        if(context)InterlockedExchange(&g_backendMode,1);
        else if(InterlockedCompareExchange(&g_backendMode,0,0)==1)InterlockedExchange(&g_backendMode,-1);
        g_skipSwap=(InterlockedCompareExchange(&g_displayOmitted,0,0)&1)!=0;
        if(!InterlockedCompareExchange(&g_armed,0,0)){if(g_skipSwap)InterlockedExchange(&g_forceCPU,1);return;}
        VerifySimulationAudit();
        std::shared_ptr<const HardwareFrameBridge::Unit> unit;std::shared_ptr<const WorldFrame> frame;
        unsigned long long serial;DWORD at,worldAt;
        AcquireSRWLockShared(&g_mailboxLock);unit=g_mailbox;serial=g_serial;at=g_publishedAt;
        frame=g_worldFrame;worldAt=g_worldAt;
        g_renderer.placement=g_placement;if(GetTickCount()-g_placementAt>1500)g_renderer.placement.valid=false;
        ReleaseSRWLockShared(&g_mailboxLock);
        bool world=frame && InterlockedCompareExchange(&g_world,0,0) && InterlockedCompareExchange(&g_sceneHardware,0,0) && GetTickCount()-worldAt<=250;
        if(world){unit=frame->unit;serial=frame->serial;}
        if(!world && (!InterlockedCompareExchange(&g_show,0,0) || !unit || GetTickCount()-at>1500))
        {if(g_skipSwap)InterlockedExchange(&g_forceCPU,1);InterlockedExchange(&g_backendGood,0);InterlockedExchange(&g_replacedCount,0);InterlockedExchange(&g_worldPercent,0);PresentedCounts(0,InterlockedCompareExchange(&g_visibleCount,0,0));return;}
        LARGE_INTEGER begin,end,frequency;QueryPerformanceCounter(&begin);
        static LARGE_INTEGER timerFrequency={};if(!timerFrequency.QuadPart)QueryPerformanceFrequency(&timerFrequency);frequency=timerFrequency;
        unsigned modelPassesBefore=g_renderer.unitRenders;
        bool unitRerender=g_renderer.serial!=serial;
        bool good=false;
        try {good=world ? PresentWorld(g_renderer,*frame) : Present(g_renderer,*unit,serial,true);}
        catch(...){g_renderer.failed=true;Log("fallback=presentation C++ exception");}
        if(g_renderer.failed){InterlockedExchange(&g_backendMode,-1);InterlockedExchange(&g_armed,0);}
        LONG percent=0;
        if(world && good)
        {
            g_ownedFrameComplete=true;
            g_skipSwap=false;InterlockedExchange(&g_backendGood,1);InterlockedExchange(&g_forceCPU,0);
            InterlockedExchange(&g_consumedFrame,static_cast<LONG>(frame->frame));TestBackendPixels(*frame);
            const auto statistics=SummarizeWorld(*frame);
            percent=statistics.total ? static_cast<LONG>(100*statistics.eligible/statistics.total) : 0;
            unsigned draws=statistics.draws;
            InterlockedExchange(&g_nativeCount,static_cast<LONG>(draws));
            unsigned skipped=statistics.skipped;
            InterlockedExchange(&g_replacedCount,skipped);
            PresentedCounts(draws,frame->subjects);
            InterlockedExchange(&g_worldPercent,percent);
        }
        if(!world || !good){if(g_skipSwap)InterlockedExchange(&g_forceCPU,1);InterlockedExchange(&g_backendGood,0);InterlockedExchange(&g_replacedCount,0);InterlockedExchange(&g_worldPercent,0);InterlockedExchange(&g_nativeCount,0);PresentedCounts(0,InterlockedCompareExchange(&g_visibleCount,0,0));}
        QueryPerformanceCounter(&end);
        double submitMs=(end.QuadPart-begin.QuadPart)*1000.0/frequency.QuadPart;
        if(world && good && frame)ConsiderCapturedScene(frame,g_renderer.worldWidth,g_renderer.worldHeight,submitMs);
        static DWORD lastSlow=0;DWORD now=GetTickCount();bool slow=(submitMs>=8 || g_renderer.gpuNs>=8000000 || g_lastPresentIntervalMs>=12.5) && now-lastSlow>=1000;
        if(slow)lastSlow=now;bool report=++g_swaps<=3 || g_swaps%600==0 || slow;
        if(report)Log("NATIVE swap=%u serial=%llu rendered=%u unitRerender=%u size=%ux%u triangles=%u cpuSubmitMs=%.3f gpuMs=%.3f gpuSerial=%llu gpuUnitRerender=%u colorReadbacks=0 worldReplacement=%u frame=%u nativeAreaPercent=%ld lastPresentMs=%.3f modelPasses=%u gpuFrame=%u",g_swaps,serial,good,unitRerender&&good,unit->width,unit->height,static_cast<unsigned>(unit->triangles.size()),submitMs,g_renderer.gpuNs/1000000.0,g_renderer.gpuSerial,g_renderer.gpuRerender,world&&good,world ? frame->frame : 0,percent,g_lastPresentIntervalMs,g_renderer.unitRenders-modelPassesBefore,g_renderer.gpuFrame);
        if(report && g_ownedGetStatistics)
        {
            TDrawDisplayStatistics display={sizeof(display),TDRAW_OWNED_DISPLAY_ABI};
            if(g_ownedGetStatistics(&display))
                Log("OWNED-DISPLAY swap=%u completedSwaps=%lu early=%lu late=%lu retained=%lu stockFrames=%lu stockUploads=%lu paletteUploads=%lu stockDraws=%lu",
                    g_swaps,display.swaps,display.earlyRendered,display.lateRendered,display.retained,display.stockFrames,
                    display.surfaceUploads,display.paletteUploads,display.stockDraws);
        }
        if(report)Log("MULTI units=%ld cachedImages=%u imageKB=%u materialKB=%u totalUnitRenders=%u totalTextureUploads=%u",InterlockedCompareExchange(&g_nativeCount,0,0),static_cast<unsigned>(g_renderer.images.size()),static_cast<unsigned>(g_renderer.imageBytes/1024),static_cast<unsigned>(g_renderer.materialBytes/1024),g_renderer.unitRenders,g_renderer.textureUploads);
        if(world && frame && report)Log("SPRITES frame=%u layers=%u lights=%u effectModels=%u cachedTextures=%u indexedKB=%u uploads=%u maskUploads=%u selections=%u previews=%u shadowModels=%u nativeUnderlay=preserved spriteDraws=%u atlasDraws=%u atlasQuads=%u atlasEntries=%u atlasUploads=%u atlasResets=%u maskedAtlasQuads=%u maskAtlasUploads=%u maskAtlasKiB=%u selectionBatchQuads=%u",frame->frame,
            static_cast<unsigned>(std::count_if(frame->layers.begin(),frame->layers.end(),[](const Layer& value){return !!value.sprite;})),
            static_cast<unsigned>(std::count_if(frame->layers.begin(),frame->layers.end(),[](const Layer& value){return !!value.sprite && value.spriteMode==2;})),
            static_cast<unsigned>(std::count_if(frame->layers.begin(),frame->layers.end(),[](const Layer& value){return value.effect && !value.unit->skinned->shadow;})),static_cast<unsigned>(g_renderer.sprites.size()),static_cast<unsigned>(g_renderer.spriteBytes/1024),g_renderer.spriteUploads,g_renderer.spriteMaskUploads,
            static_cast<unsigned>(std::count_if(frame->layers.begin(),frame->layers.end(),[](const Layer& value){return value.lineColor>=0;})),static_cast<unsigned>(std::count_if(frame->layers.begin(),frame->layers.end(),[](const Layer& value){return value.preview;})),static_cast<unsigned>(std::count_if(frame->layers.begin(),frame->layers.end(),[](const Layer& value){return value.effect && value.unit->skinned->shadow;})),g_renderer.spriteDraws,g_renderer.atlasDraws,g_renderer.atlasQuads,static_cast<unsigned>(g_renderer.atlasSprites.size()),g_renderer.atlasUploads,g_renderer.atlasResets,g_renderer.atlasMaskQuads,g_renderer.atlasMaskUploads,g_renderer.atlasDimension*g_renderer.atlasMaskHeight/1024,g_renderer.atlasLineQuads);
        if(world && frame && report)Log("EFFECT-ATLAS frame=%u models=%u pages=%u allocations=%u batchedQuads=%u maxExtraTargetMiB=128 chunks=%u instancedDraws=%u instancedModels=%u mergedEffectDraws=%u mergedEffectModels=%u",frame->frame,g_renderer.effectAtlasModels,g_renderer.effectAtlasPages,g_renderer.effectAtlasAllocations,g_renderer.effectAtlasQuads,g_renderer.modelAtlasChunks,g_renderer.instancedDraws,g_renderer.instancedModels,g_renderer.mergedEffectDraws,g_renderer.mergedEffectModels);
        if(world && frame && report)Log("CAPTURE-WORK frame=%u nativePrepareMs=%.3f prepareIncludesUnitSnapshot=1 finalSnapshotMs=%.3f composeThreadCycles=%llu cycleScope=engine-thread-not-milliseconds",frame->frame,frame->nativePrepareMs,frame->finalSnapshotMs,frame->composeThreadCycles);
        if(world && frame && report)Log("CAPTURE frame=%u composeMs=%.3f recoveryMs=%.3f recoveryCalls=%u recoveryCaches=%u copiedRecoveryPixels=%llu overlayRecoveryMs=%.3f effectRasterizations=%u effectTileHits=%u unitSnapshotMs=%.3f effectSnapshotMs=%.3f spriteSnapshotMs=%.3f sourceHits=%u spriteDecodes=%u layerLimitRejects=%u layerLimit=%u emptyOverlapRejects=%u preparedGeometryKiB=%u",frame->frame,frame->composeMs,frame->recoveryMs,frame->recoveryCalls,frame->recoveryCaches,frame->recoveryPixels,frame->overlayRecoveryMs,frame->effectRasterizations,frame->effectTileHits,frame->unitSnapshotMs,frame->effectSnapshotMs,frame->spriteSnapshotMs,frame->sourceHits,frame->spriteDecodes,frame->layerLimitRejects,MaxWorldLayers,frame->emptyOverlapRejects,frame->preparedGeometryKiB);
        if(world && frame && report && frame->queuedPolygons)
            Log("SOLID-POLYGON frame=%u queued=%u originalDrawOmitted=1",frame->frame,frame->queuedPolygons);
        if(world && frame && report && frame->earlyChecks)
            Log("POSE-PACKET frame=%u candidates=%u dirtyCompositesSkipped=%u cachedCompositesSkipped=%u noStockCache=%u",
                frame->frame,frame->earlyChecks,frame->earlyDraws,frame->cleanCacheDraws,frame->poseOnlyDraws);
        if(world && frame && report && (frame->battleFullPasses || frame->battleFlashPasses))
            Log("BATTLE-SPRITE-PASS frame=%u full=%u flashOnly=%u sprites=%u flashes=%u models=%u",frame->frame,
                frame->battleFullPasses,frame->battleFlashPasses,frame->battleSprites,frame->battleFlashes,frame->battleModels);
        if(world && frame && report && frame->particleBatches)
            Log("PARTICLE-SPRITE-PASS frame=%u systems=%u sprites=%u stockDrawOmitted=1",
                frame->frame,frame->particleBatches,frame->particleSprites);
        if(world && frame && report)
        {
            const auto& c=frame->modelCaptureCosts;double ms=1000.0/frequency.QuadPart;
            Log("MODEL-CAPTURE frame=%u requests=%llu hits=%llu misses=%llu comparisons=%llu evictions=%llu stampMs=%.3f lookupMs=%.3f buildMs=%.3f entries=%llu assetKiB=%llu workspaceKiB=%llu unitAssetKiB=%llu effectAssetKiB=%llu normalFaces=%llu uncachedNormalFacesSkipped=%llu shadeCopyBytes=%llu weakRescues=%llu weakMetadataKiB=%llu",frame->frame,c.requests,c.hits,c.misses,c.comparisons,c.evictions,c.stampTicks*ms,c.lookupTicks*ms,c.buildTicks*ms,c.entries,c.bytes/1024,c.workspaceBytes/1024,c.unitBytes/1024,c.effectBytes/1024,c.normalFaces,c.uncachedNormalFacesSkipped,c.shadeTableBytes,c.rescues,c.weakBytes/1024);
            Log("STOCK-WORLD frame=%u spriteCalls=%u sourcePixels=%llu lightCalls=%u lightSourcePixels=%llu independentGpuLights=%u independentGpuLightSourcePixels=%llu unClippedDeclaredSourceArea=1",frame->frame,frame->stockWorldSprites,frame->stockWorldPixels,frame->stockWorldLights,frame->stockLightPixels,frame->independentLights,frame->independentLightPixels);
            Log("EFFECT-TEMPLATES frame=%u sharedRequests=%llu sharedHits=%llu validatedBytes=%llu stableTexturedRequests=%llu stableTexturedHits=%llu",frame->frame,c.sharedEffectRequests,c.sharedEffectHits,c.sharedEffectBytes,c.stableEffectRequests,c.stableEffectHits);
            Log("SURFACE-COST frame=%u backLockMs=%.3f snapshotLockMs=%.3f displayMutexMs=%.3f priorPresentApiMs=%.3f priorPresentFrame=%u elapsedApiCallsNotCpuBusyTime=1",frame->frame,frame->backSurfaceLockMs,frame->snapshotSurfaceLockMs,frame->displayMutexMs,frame->priorSurfacePresentMs,frame->priorSurfacePresentFrame);
            const auto& reuse=frame->recoveryCache;Log("RECOVERY-REUSE frame=%u entries=%u KiB=%u hits=%llu builds=%llu replacedOldPoses=%llu capMiB=16 identityCap=1024 weakAssetOwnership=1",frame->frame,static_cast<unsigned>(reuse.entries),static_cast<unsigned>(reuse.bytes/1024),reuse.hits,reuse.builds,reuse.replacements);
            Log("NANOLATHE frame=%u dots=%u tiles=%u maxPointRecords=262144 drawnPoints=%u draws=%u",frame->frame,frame->nanoDots,frame->nanoTiles,g_renderer.nanoRenderedPoints,g_renderer.nanoDraws);
            const auto& nano=frame->stockNano;Log("STOCK-NANO frame=%u dots=%u tiles=%u spans=%u flushes=%u flushMs=%.3f mode=original-indexed gpuParticleDraws=0",frame->frame,nano.dots,nano.tiles,nano.spans,nano.flushes,nano.flushMs);
            const auto& cpu=frame->cpuSprites;Log("CPU-SPRITE frame=%u keyed=%u remapped=%u sourceCacheMiss=%u sourceRejected=%u overlapRejected=%u visitedPixels=%llu checkMs=%.3f drawMs=%.3f cpuCacheKiB=%u rawDraws=%u rleDraws=%u remapDraws=%u simpleRleKept=%u overwriteOnlyRemaps=%u gpuWorkAdded=0",frame->frame,cpu.keyed,cpu.remapped,cpu.sourceMiss,cpu.sourceRejected,cpu.overlapRejected,cpu.pixels,cpu.checkMs,cpu.drawMs,static_cast<unsigned>(cpu.cacheBytes/1024),cpu.rawDraws,cpu.rleDraws,cpu.remapDraws,cpu.simpleRleKept,cpu.overwriteOnly);
            Log("EFFECT-MEMORY frame=%u compactMasks=%u logicalMaskKiB=%u residentMaskKiB=%u overlapMapBytes=%u",frame->frame,frame->compactMasks,static_cast<unsigned>(frame->logicalMaskBytes/1024),static_cast<unsigned>(frame->denseMaskBytes/1024),static_cast<unsigned>(frame->coverageBytes));
            Log("EFFECT-UPLOAD frame=%u spriteCalls=%u spriteBytes=%u spriteCpuMs=%.3f maskCpuMs=%.3f scratchAllocationCpuMs=%.3f maskBytes=%u maskSkips=%u atlasStorageAllocations=%u timings=cpu-submission-not-gpu",frame->frame,g_renderer.atlasUploadCalls,g_renderer.atlasUploadBytes,g_renderer.atlasUploadMs,g_renderer.maskUploadMs,g_renderer.scratchAllocationMs,g_renderer.maskUploadBytes,g_renderer.maskUploadSkips,g_renderer.atlasStorageAllocations);
            Log("TILE-REUSE frame=%u hits=%u misses=%u clears=%u ownedStampAndWeakIdentityKiB=%u capMiB=16 extraGpuTargets=0 maskUploadCalls=%u",frame->frame,g_renderer.tileHits,g_renderer.tileMisses,g_renderer.tileClears,static_cast<unsigned>(g_renderer.tileStampBytes/1024),g_renderer.maskUploadCalls);
            Log("PIPELINE frame=%u baseCpuMs=%.3f boundsCpuMs=%.3f spritePrepCpuMs=%.3f initialModelPrepCpuMs=%.3f orderedCompositionCpuMs=%.3f timings=cpu-submission-not-gpu",frame->frame,g_renderer.baseCpuMs,g_renderer.boundsCpuMs,g_renderer.spritePrepCpuMs,g_renderer.modelPrepCpuMs,g_renderer.orderedCpuMs);
            Log("BASE-REUSE frame=%u uploadBytes=%u uploadCalls=%u comparedRowBytes=%u sourceDraws=%u sourcePixels=%u cacheKiB=%u capMiB=16",frame->frame,static_cast<unsigned>(g_renderer.baseUploadBytes),g_renderer.baseUploadCalls,static_cast<unsigned>(g_renderer.baseCheckBytes),g_renderer.baseSourceDraws,static_cast<unsigned>(g_renderer.baseSourcePixels),static_cast<unsigned>(g_renderer.baseIndices.capacity()/1024));
        }
        if(world && frame && report)
        {
            std::set<std::tuple<uintptr_t,std::array<WORD,3>,unsigned,unsigned,unsigned,unsigned>> poses;unsigned rigid=0;
            for(const auto& layer:frame->layers)if(layer.draw && layer.effect && layer.unit && layer.unit->skinned)
            {
                const auto& u=*layer.unit;const auto& model=*u.skinned;
                if(!model.shadow && !model.constructing && !model.lit && !model.previous && model.current.pieces.size()==1)
                {++rigid;poses.emplace(reinterpret_cast<uintptr_t>(model.mesh.get()),model.current.body,u.width,u.height,u.rasterScale,u.rasterScaleY);}
            }
            Log("EFFECT-COST frame=%u rigidModels=%u distinctRigidPoses=%u atlasOriginalSourcePixels=%llu atlasRasterSourcePixels=%llu",frame->frame,rigid,static_cast<unsigned>(poses.size()),g_renderer.atlasOriginalPixels,g_renderer.atlasRasterPixels);
        }
        if(unit->skinned && report)Log("SKELETON restVertices=%u bones=%u geometryUploads=%u displayTarget=%ux%u stockSurfaceRGB=0 GPUvertexTransforms=1",static_cast<unsigned>(unit->skinned->mesh->vertices.size()),static_cast<unsigned>(unit->skinned->current.pieces.size()),GpuModels::GeometryUploads(),g_renderer.worldWidth,g_renderer.worldHeight);
    }
    void PreparePresentationGuarded()
    {
        DWORD error=GetLastError();__declspec(align(16)) BYTE saved[512];DWORD mxcsr=0x1F80;
        __asm
        {
            lea eax,saved
            fxsave [eax]
            fninit
            ldmxcsr mxcsr
        }
        __try{__try{OnSwap();}__except(EXCEPTION_EXECUTE_HANDLER){InterlockedExchange(&g_armed,0);InterlockedExchange(&g_forceCPU,1);g_skipSwap=(InterlockedCompareExchange(&g_displayOmitted,0,0)&1)!=0;Log("fallback=guarded presentation exception");}}
        __finally
        {
            __asm
            {
                lea eax,saved
                fxrstor [eax]
            }
            SetLastError(error);
        }
    }
    void RecordPresentation(BOOL result)
    {
        if(result)
        {
            static LARGE_INTEGER previous={},start={},frequency={};static unsigned frames=0;static double worst=0;
            LARGE_INTEGER now;QueryPerformanceCounter(&now);if(!frequency.QuadPart)QueryPerformanceFrequency(&frequency);
            if(previous.QuadPart){g_lastPresentIntervalMs=(now.QuadPart-previous.QuadPart)*1000.0/frequency.QuadPart;worst=(std::max)(worst,g_lastPresentIntervalMs);}
            previous=now;if(!start.QuadPart)start=now;++frames;
            if(now.QuadPart-start.QuadPart>=frequency.QuadPart)
            {
                InterlockedExchange(&g_presentFps10,static_cast<LONG>(frames*10.0*frequency.QuadPart/(now.QuadPart-start.QuadPart)));
                InterlockedExchange(&g_worstPresentMs10,static_cast<LONG>(worst*10));start=now;frames=0;worst=0;
            }
        }
        if(InterlockedCompareExchange(&g_benchmark,0,0))InterlockedIncrement(&g_testSwapSequence);
    }
    BOOL WINAPI Swap(HDC dc)
    {
        PreparePresentationGuarded();
        if(g_skipSwap){DrainCPUResume();return TRUE;}
        BOOL result=g_original(dc);RecordPresentation(result);return result;
    }
    struct PresentationWindow
    {
        int mode=-1,focus=-1;
        LONG epoch=-1;
        unsigned swaps=0,native=0,gamePresents=0,over50Ms=0;
        LONGLONG start=0,gaps=0,before=0,callback=0,output=0,worst=0;
    };
    struct OwnedPresentationTiming
    {
        DWORD thread=0;
        LARGE_INTEGER started={},submitted={},lastSwap={};
        DWORD phase=0;
        LONG lastProducer=0;
        bool shader=false;
        HDC dc=nullptr;
        HWND window=nullptr;
        int focus=-1;
        LONGLONG focusPoll=0;
        PresentationWindow samples;
    };
    OwnedPresentationTiming ownedTiming;
    volatile LONG producerPresents=0;

    struct SimulationWork
    {
        LONGLONG first=0,last=0,elapsed=0;
        unsigned batches=0,ticks=0;
    };

    // The producer owns both samples. Discard incomplete intervals and work
    // that belongs to a previous rendering mode or an interrupted draw.
    struct SimulationTiming
    {
        LONGLONG start=0;
        DWORD before=0;
        SimulationWork pending;

        void Begin(LONGLONG now,DWORD tick){start=now;before=tick;}
        void End(LONGLONG now,DWORD tick)
        {
            if(start && now>=start)
            {
                const DWORD advanced=tick-before;
                // The retail catch-up scheduler caps this call at five ticks.
                if(advanced<=5)
                {
                    if(!pending.batches)pending.first=start;
                    pending.last=now;
                    pending.elapsed+=now-start;
                    ++pending.batches;
                    pending.ticks+=advanced;
                }
            }
            start=0;
        }
        SimulationWork Take(LONGLONG after,LONGLONG before)
        {
            const SimulationWork work=pending;
            *this={};
            return after && work.first>=after && work.last<=before ? work : SimulationWork{};
        }
    };
    SimulationTiming simulationTiming;
    bool simulationTimingInstalled=false;

    struct ProducerTiming
    {
        DWORD thread=0;
        LONG epoch=-1;
        int mode=-1;
        unsigned frames=0,copies=0;
        LONGLONG begin=0,copied=0,lastEnd=0,windowStart=0;
        LONGLONG total=0,between=0,draw=0,throughCopy=0,afterCopy=0,publish=0,worst=0;
        SimulationWork frameSimulation,windowSimulation;
        std::array<LONGLONG,4> phaseStamps={};
        std::array<LONGLONG,5> phaseTotals={};
        unsigned phaseSamples=0;
        std::array<LONGLONG,6> effectTotals={};
        std::array<unsigned,6> effectCalls={};
        unsigned fastGafBypasses=0;
        std::array<LONGLONG,3> effectsSubStamps={};
        std::array<LONGLONG,4> effectsSubTotals={};
        unsigned effectsSubSamples=0;
        unsigned solidRectCount=0,solidRectRejected=0,solidRectBatched=0;
        double windowRecoveryMs=0,windowOverlayRecMs=0,windowFinalSnapMs=0,windowUnitSnapMs=0,windowPrepareMs=0,windowFlipMs=0;
        unsigned windowRecoveryCalls=0,windowHwFrames=0;
    };
    ProducerTiming producerTiming;

    void StartProducerFrame()
    {
        if(!g_ownedConnect || !InterlockedCompareExchange(&g_sessionActive,0,0))return;
        auto& timing=producerTiming;
        DWORD thread=GetCurrentThreadId();
        LONG epoch=InterlockedCompareExchange(&g_sessionEpoch,0,0);
        int mode=ModelOptions::GPU()?1:0;
        if(timing.thread!=thread || timing.epoch!=epoch || timing.mode!=mode)
        {
            timing={};
            timing.thread=thread;
            timing.epoch=epoch;
            timing.mode=mode;
        }
        LARGE_INTEGER now;QueryPerformanceCounter(&now);
        timing.begin=now.QuadPart;
        timing.copied=0;
        timing.frameSimulation=simulationTiming.Take(timing.lastEnd,now.QuadPart);
        timing.phaseStamps.fill(0);
        timing.effectsSubStamps.fill(0);
    }

    struct ProducerFrameEnd
    {
        LONGLONG publishing=0;
        explicit ProducerFrameEnd(bool menu)
        {
            if(menu || !g_ownedConnect || !producerTiming.begin || producerTiming.thread!=GetCurrentThreadId())return;
            LARGE_INTEGER now;QueryPerformanceCounter(&now);
            publishing=now.QuadPart;
        }
        ~ProducerFrameEnd()
        {
            if(!publishing)return;
            auto& timing=producerTiming;
            LARGE_INTEGER end;QueryPerformanceCounter(&end);
            LONGLONG begin=timing.begin,copy=timing.copied,prior=timing.lastEnd;
            timing.begin=0;
            timing.lastEnd=end.QuadPart;
            if(!prior || begin<prior || timing.mode!=(ModelOptions::GPU()?1:0))
            {
                timing.windowStart=end.QuadPart;
                timing.frames=timing.copies=0;
                timing.total=timing.between=timing.draw=timing.throughCopy=timing.afterCopy=timing.publish=timing.worst=0;
                timing.windowSimulation={};
                timing.phaseTotals.fill(0);
                timing.phaseSamples=0;
                timing.effectTotals.fill(0);
                timing.effectCalls.fill(0);
                timing.fastGafBypasses=0;
                timing.effectsSubTotals.fill(0);
                timing.effectsSubSamples=0;
                timing.solidRectCount=timing.solidRectRejected=timing.solidRectBatched=0;
                timing.windowRecoveryMs=timing.windowOverlayRecMs=timing.windowFinalSnapMs=timing.windowUnitSnapMs=timing.windowPrepareMs=timing.windowFlipMs=0;
                timing.windowRecoveryCalls=timing.windowHwFrames=0;
                return;
            }

            ++timing.frames;
            LONGLONG interval=end.QuadPart-prior;
            timing.total+=interval;
            timing.between+=begin-prior;
            timing.draw+=publishing-begin;
            timing.publish+=end.QuadPart-publishing;
            timing.worst=(std::max)(timing.worst,interval);
            timing.windowSimulation.elapsed+=timing.frameSimulation.elapsed;
            timing.windowSimulation.batches+=timing.frameSimulation.batches;
            timing.windowSimulation.ticks+=timing.frameSimulation.ticks;
            if(copy>=begin && copy<=publishing)
            {
                ++timing.copies;
                timing.throughCopy+=copy-begin;
                timing.afterCopy+=publishing-copy;
                const auto& phases=timing.phaseStamps;
                // If the air pass was bypassed, the effects route joins at
                // overlays without hitting its normal handoff site.
                const LONGLONG airStart=phases[2]?phases[2]:phases[3];
                if(phases[0]>=begin && phases[1]>=phases[0] && airStart>=phases[1] && phases[3]>=airStart && copy>=phases[3])
                {
                    timing.phaseTotals[0]+=phases[0]-begin;
                    timing.phaseTotals[1]+=phases[1]-phases[0];
                    timing.phaseTotals[2]+=airStart-phases[1];
                    timing.phaseTotals[3]+=phases[3]-airStart;
                    timing.phaseTotals[4]+=copy-phases[3];
                    ++timing.phaseSamples;
                    const auto& sub=timing.effectsSubStamps;
                    if(sub[0]>=phases[1] && sub[1]>=sub[0] && sub[2]>=sub[1] && airStart>=sub[2])
                    {
                        timing.effectsSubTotals[0]+=sub[0]-phases[1];
                        timing.effectsSubTotals[1]+=sub[1]-sub[0];
                        timing.effectsSubTotals[2]+=sub[2]-sub[1];
                        timing.effectsSubTotals[3]+=airStart-sub[2];
                        ++timing.effectsSubSamples;
                    }
                }
            }
            static LARGE_INTEGER frequency={};
            if(!frequency.QuadPart)QueryPerformanceFrequency(&frequency);
            if(end.QuadPart-timing.windowStart<2*frequency.QuadPart)return;
            double unit=1000.0/frequency.QuadPart;
            double frameMs=unit/timing.frames;
            double copyMs=timing.copies?unit/timing.copies:0;
            Log("CPU-PERF mode=%s epoch=%ld tickMs=%lu frames=%u copySamples=%u producerFps=%.2f avgFrameMs=%.3f worstMs=%.3f avgBetweenFramesMs=%.3f avgDrawToPresentMs=%.3f avgThroughCopyMs=%.3f avgAfterCopyMs=%.3f avgPublishMs=%.3f",
                timing.mode?"hardware":"stock",timing.epoch,GetTickCount(),timing.frames,timing.copies,
                timing.frames*static_cast<double>(frequency.QuadPart)/timing.total,
                timing.total*frameMs,timing.worst*unit,timing.between*frameMs,timing.draw*frameMs,
                timing.throughCopy*copyMs,timing.afterCopy*copyMs,timing.publish*frameMs);
            if(simulationTimingInstalled)
                Log("SIM-PERF mode=%s epoch=%ld tickMs=%lu frames=%u batches=%u ticks=%u avgStepMs=%.3f stepMsPerSecond=%.1f remainingBetweenMs=%.3f",
                    timing.mode?"hardware":"stock",timing.epoch,GetTickCount(),timing.frames,timing.windowSimulation.batches,
                    timing.windowSimulation.ticks,timing.windowSimulation.elapsed*frameMs,
                    1000.0*timing.windowSimulation.elapsed/timing.total,(timing.between-timing.windowSimulation.elapsed)*frameMs);
            if(timing.phaseSamples)
            {
                const double sampleMs=unit/timing.phaseSamples;
                Log("WORLD-CPU-PERF mode=%s tickMs=%lu frames=%u terrainAndSortMs=%.3f groundPassMs=%.3f effectsPassMs=%.3f airPassMs=%.3f overlaysAndCopyMs=%.3f",
                    timing.mode?"hardware":"stock",GetTickCount(),timing.phaseSamples,timing.phaseTotals[0]*sampleMs,
                    timing.phaseTotals[1]*sampleMs,timing.phaseTotals[2]*sampleMs,timing.phaseTotals[3]*sampleMs,timing.phaseTotals[4]*sampleMs);
            }
            if(timing.mode)
            {
                const DWORD rectFast=static_cast<DWORD>(InterlockedExchange(reinterpret_cast<volatile LONG*>(&g_fastRectGate.fastBypasses),0));
                const DWORD gafFast=static_cast<DWORD>(InterlockedExchange(reinterpret_cast<volatile LONG*>(&g_fastRectGate.gafFastBypasses),0));
                Log("EFFECTS-BREAKDOWN tickMs=%lu frames=%u particleBankMs=%.3f(%u) particleSysMs=%.3f(%u) explosionMs=%.3f(%u) effectModelMs=%.3f(%u) worldGafMs=%.3f(%u) polygonMs=%.3f(%u) fastGafBypassed=%u solidRect=%u(rej=%u,batch=%u) rectFast=%lu gafFast=%lu nanoFlushMs=%.3f(%u)",
                    GetTickCount(),timing.frames,
                    timing.effectTotals[0]*frameMs,timing.effectCalls[0],
                    timing.effectTotals[1]*frameMs,timing.effectCalls[1],
                    timing.effectTotals[2]*frameMs,timing.effectCalls[2],
                    timing.effectTotals[3]*frameMs,timing.effectCalls[3],
                    timing.effectTotals[4]*frameMs,timing.effectCalls[4],
                    timing.effectTotals[5]*frameMs,timing.effectCalls[5],
                    timing.fastGafBypasses,timing.solidRectCount,timing.solidRectRejected,timing.solidRectBatched,
                    static_cast<unsigned long>(rectFast),static_cast<unsigned long>(gafFast),
                    timing.frames?g_windowNanoFlushMs/timing.frames:0.0,g_windowNanoFlushes);
                g_windowNanoFlushes=0;g_windowNanoFlushMs=0;
                if(timing.effectsSubSamples)
                {
                    const double subMs=unit/timing.effectsSubSamples;
                    Log("EFFECTS-SUB tickMs=%lu frames=%u bank5Ms=%.3f bank6AndWeaponsMs=%.3f explosionsMs=%.3f bank7Ms=%.3f",
                        GetTickCount(),timing.effectsSubSamples,
                        timing.effectsSubTotals[0]*subMs,timing.effectsSubTotals[1]*subMs,
                        timing.effectsSubTotals[2]*subMs,timing.effectsSubTotals[3]*subMs);
                }
                if(timing.windowHwFrames)
                {
                    const double invHw=1.0/timing.windowHwFrames;
                    Log("HW-COST tickMs=%lu captured=%u unitSnapMs=%.3f prepareMs=%.3f recoveryMs=%.3f(%u) overlayRecMs=%.3f finalSnapMs=%.3f flipMs=%.3f",
                        GetTickCount(),timing.windowHwFrames,
                        timing.windowUnitSnapMs*invHw,timing.windowPrepareMs*invHw,
                        timing.windowRecoveryMs*invHw,timing.windowRecoveryCalls,
                        timing.windowOverlayRecMs*invHw,timing.windowFinalSnapMs*invHw,
                        timing.windowFlipMs*invHw);
                }
            }
            timing.windowStart=end.QuadPart;
            timing.frames=timing.copies=0;
            timing.total=timing.between=timing.draw=timing.throughCopy=timing.afterCopy=timing.publish=timing.worst=0;
            timing.windowSimulation={};
            timing.phaseTotals.fill(0);
            timing.phaseSamples=0;
            timing.effectTotals.fill(0);
            timing.effectCalls.fill(0);
            timing.fastGafBypasses=0;
            timing.effectsSubTotals.fill(0);
            timing.effectsSubSamples=0;
            timing.solidRectCount=timing.solidRectRejected=timing.solidRectBatched=0;
            timing.windowRecoveryMs=timing.windowOverlayRecMs=timing.windowFinalSnapMs=timing.windowUnitSnapMs=timing.windowPrepareMs=timing.windowFlipMs=0;
            timing.windowRecoveryCalls=timing.windowHwFrames=0;
        }
    };

    void RecordPresentationWindow(LONGLONG now,LONGLONG frequency,unsigned presents)
    {
        auto& window=ownedTiming.samples;
        if(!InterlockedCompareExchange(&g_sessionActive,0,0))
        {
            window=PresentationWindow();
            return;
        }
        if(!ownedTiming.focusPoll || now-ownedTiming.focusPoll>=frequency/4)
        {
            ownedTiming.focusPoll=now;
            ownedTiming.focus=ownedTiming.window?GetForegroundWindow()==ownedTiming.window:-1;
        }
        int mode=ModelOptions::GPU()?1:0;
        LONG epoch=InterlockedCompareExchange(&g_sessionEpoch,0,0);
        if(window.mode!=mode || window.focus!=ownedTiming.focus || window.epoch!=epoch)
        {
            window=PresentationWindow();
            window.mode=mode;
            window.focus=ownedTiming.focus;
            window.epoch=epoch;
            window.start=now;
            Log("DISPLAY-MODE mode=%s foreground=%d epoch=%ld tickMs=%lu",
                mode?"hardware":"stock",window.focus,epoch,GetTickCount());
            return;
        }
        LONGLONG elapsed=now-ownedTiming.lastSwap.QuadPart;
        if(!ownedTiming.lastSwap.QuadPart || elapsed<=0)return;
        ++window.swaps;
        window.native+=g_ownedFrameComplete?1:0;
        window.gamePresents+=presents;
        window.over50Ms+=elapsed>=frequency/20;
        window.gaps+=elapsed;
        window.before+=ownedTiming.started.QuadPart-ownedTiming.lastSwap.QuadPart;
        window.callback+=ownedTiming.submitted.QuadPart-ownedTiming.started.QuadPart;
        window.output+=now-ownedTiming.submitted.QuadPart;
        window.worst=(std::max)(window.worst,elapsed);
        if(now-window.start<frequency*2)return;
        double msPerTick=1000.0/frequency;
        double meanMs=msPerTick/window.swaps;
        Log("DISPLAY-PERF mode=%s foreground=%d epoch=%ld tickMs=%lu swaps=%u gamePresents=%u gpuFrames=%u presentFps=%.2f avgGapMs=%.3f worstMs=%.3f over50Ms=%u avgBeforeMs=%.3f avgCallbackMs=%.3f avgOutputMs=%.3f",
            mode?"hardware":"stock",window.focus,epoch,GetTickCount(),window.swaps,window.gamePresents,window.native,
            window.swaps*static_cast<double>(frequency)/window.gaps,
            window.gaps*meanMs,window.worst*msPerTick,window.over50Ms,window.before*meanMs,window.callback*meanMs,window.output*meanMs);
        window={};
        window.mode=mode;
        window.focus=ownedTiming.focus;
        window.epoch=epoch;
        window.start=now;
    }

    void RecordOwnedGap(BOOL result)
    {
        if(!result || !ownedTiming.started.QuadPart || !ownedTiming.submitted.QuadPart)return;
        static LARGE_INTEGER frequency={};
        if(!frequency.QuadPart)QueryPerformanceFrequency(&frequency);
        LARGE_INTEGER now;QueryPerformanceCounter(&now);
        LONGLONG elapsed=now.QuadPart-ownedTiming.lastSwap.QuadPart;
        const LONG producer=InterlockedCompareExchange(&producerPresents,0,0);
        if(ownedTiming.lastSwap.QuadPart && elapsed>=frequency.QuadPart/10 &&
            InterlockedCompareExchange(&g_sessionActive,0,0))
        {
            double msPerTick=1000.0/frequency.QuadPart;
            Log("DISPLAY-GAP totalMs=%.3f beforeCallbackMs=%.3f callbackMs=%.3f outputAndSwapMs=%.3f gamePresents=%lu phase=%lu shader=%u",
                elapsed*msPerTick,(ownedTiming.started.QuadPart-ownedTiming.lastSwap.QuadPart)*msPerTick,
                (ownedTiming.submitted.QuadPart-ownedTiming.started.QuadPart)*msPerTick,(now.QuadPart-ownedTiming.submitted.QuadPart)*msPerTick,
                static_cast<DWORD>(producer)-static_cast<DWORD>(ownedTiming.lastProducer),
                ownedTiming.phase,ownedTiming.shader);
        }
        RecordPresentationWindow(now.QuadPart,frequency.QuadPart,
            static_cast<DWORD>(producer)-static_cast<DWORD>(ownedTiming.lastProducer));
        ownedTiming.lastSwap=now;
        ownedTiming.lastProducer=producer;
    }

    int WINAPI OwnedBefore(void*,const TDrawDisplayFrame* frame)
    {
        if(!frame || frame->size!=sizeof(*frame) || frame->abi!=TDRAW_OWNED_DISPLAY_ABI ||
            frame->api!=TDRAW_DISPLAY_OPENGL || frame->width<1 || frame->height<1)
            return InterlockedCompareExchange(&g_displayOmitted,0,0)?TDRAW_DISPLAY_RETAIN:TDRAW_DISPLAY_PASSTHROUGH;
        const DWORD thread=GetCurrentThreadId();
        if(ownedTiming.thread!=thread){ownedTiming={};ownedTiming.thread=thread;}
        if(ownedTiming.dc!=frame->dc)
        {
            ownedTiming.dc=frame->dc;
            ownedTiming.window=GetAncestor(WindowFromDC(frame->dc),GA_ROOT);
            ownedTiming.focusPoll=0;
        }
        QueryPerformanceCounter(&ownedTiming.started);
        ownedTiming.phase=frame->phase;
        ownedTiming.shader=frame->shaderInput!=FALSE;
        g_shaderInput=ownedTiming.shader;
        PreparePresentationGuarded();
        g_shaderInput=false;
        QueryPerformanceCounter(&ownedTiming.submitted);
        if(g_skipSwap){DrainCPUResume();return TDRAW_DISPLAY_RETAIN;}
        return g_ownedFrameComplete?TDRAW_DISPLAY_RENDERED:TDRAW_DISPLAY_PASSTHROUGH;
    }
    void WINAPI OwnedAfter(void*,BOOL result)
    {
        DWORD error=GetLastError();__declspec(align(16)) BYTE saved[512];
        __asm {
            lea eax,saved
            fxsave [eax]
        }
        __try{RecordOwnedGap(result);RecordPresentation(result);}
        __finally{__asm {
                lea eax,saved
                fxrstor [eax]
            }SetLastError(error);}
    }
    // This bounded import walker is shared with the malformed-PE regression check.
    DWORD* FindSwapSlot(BYTE* base,size_t size)
    {
        auto range=[&](size_t offset,size_t length){return offset<=size && length<=size-offset;};
        if(!range(0,sizeof(IMAGE_DOS_HEADER)))return NULL;
        auto dos=reinterpret_cast<IMAGE_DOS_HEADER*>(base);
        if(dos->e_magic!=IMAGE_DOS_SIGNATURE || dos->e_lfanew<0 || !range(dos->e_lfanew,sizeof(IMAGE_NT_HEADERS32)))return NULL;
        auto nt=reinterpret_cast<IMAGE_NT_HEADERS32*>(base+dos->e_lfanew);
        if(nt->Signature!=IMAGE_NT_SIGNATURE || nt->FileHeader.Machine!=IMAGE_FILE_MACHINE_I386 ||
            nt->FileHeader.SizeOfOptionalHeader<sizeof(IMAGE_OPTIONAL_HEADER32) || nt->OptionalHeader.Magic!=IMAGE_NT_OPTIONAL_HDR32_MAGIC ||
            nt->OptionalHeader.NumberOfRvaAndSizes<=IMAGE_DIRECTORY_ENTRY_IMPORT)return NULL;
        auto dir=nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
        if(!dir.VirtualAddress || !range(dir.VirtualAddress,dir.Size))return NULL;
        for(size_t n=0;n+sizeof(IMAGE_IMPORT_DESCRIPTOR)<=dir.Size;n+=sizeof(IMAGE_IMPORT_DESCRIPTOR))
        {
            auto d=reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base+dir.VirtualAddress+n);if(!d->Name)break;
            if(!range(d->Name,1) || !memchr(base+d->Name,0,size-d->Name))return NULL;
            if(_stricmp(reinterpret_cast<char*>(base+d->Name),"GDI32.dll"))continue;
            if(!d->OriginalFirstThunk || !d->FirstThunk)return NULL;
            for(size_t i=0;i<4096;++i)
            {
                size_t name=d->OriginalFirstThunk+i*4,slot=d->FirstThunk+i*4;
                if(!range(name,4) || !range(slot,4))return NULL;
                DWORD rva=*reinterpret_cast<DWORD*>(base+name);if(!rva)break;if(rva&IMAGE_ORDINAL_FLAG32)continue;
                if(!range(rva,3) || !memchr(base+rva+2,0,size-rva-2))return NULL;
                if(!strcmp(reinterpret_cast<char*>(base+rva+2),"SwapBuffers"))return reinterpret_cast<DWORD*>(base+slot);
            }
        }
        return NULL;
    }
}

#if HARDWARE_RENDERER_ENABLE
namespace
{
#include "NativeWorldPlan.inl"

    struct NativeSession
    {
        explicit NativeSession(HWND window,BOOL vsync):device(window,vsync!=FALSE){}
        TDrawVulkan::LiveDevice device;
        NativeWorldPlan plan;
        unsigned worldFrames=0,stockFrames=0;
        unsigned unsupportedLogs=0,multiChunkLogs=0;
        DWORD pacingAt=0;
        unsigned pacedWorld=0,pacedRetries=0,pacedEarlyRetries=0;
        double pacedPlanMs=0,pacedPresentMs=0;
        LONG epoch=-1;
        LONG lastSceneEpoch=-1;
        DWORD lastWorldAt=0;
        bool showingWorld=false;
    };
    void NativeFailed()
    {
        InterlockedExchange(&g_backendGood,0);
        InterlockedExchange(&g_forceCPU,1);
        InterlockedExchange(&g_nativeCount,0);
        InterlockedExchange(&g_replacedCount,0);
        InterlockedExchange(&g_worldPercent,0);
    }
    int NativeStockGuard()
    {
        if(TDrawNativeVulkanCommitStamp()&1)return TDRAW_VK_RETRY;
        if(!(InterlockedCompareExchange(&g_displayOmitted,0,0)&1))return TDRAW_VK_STOCK;
        // If ConfirmCPUFlip() already completed ((g_displayOmitted&3)==3), drain
        // immediately without setting g_forceCPU=1 and stalling the next world frame.
        if(DrainCPUResume())return TDRAW_VK_STOCK;
        InterlockedExchange(&g_forceCPU,1);
        if(DrainCPUResume())return TDRAW_VK_STOCK;
        return TDRAW_VK_RETRY;
    }
    VkExtent2D OutputExtent(const RECT& viewport)
    {return {unsigned(viewport.right-viewport.left),unsigned(viewport.bottom-viewport.top)};}
#ifdef TADR_DEBUG_PIPE
    void SaveNativeSmokeScreen(const BYTE* pixels,const DWORD* palette,unsigned width,unsigned height)
    {
        if(!DeleteFileA("tdraw-screen.capture"))return;
        FILE* file=nullptr;
        if(fopen_s(&file,"tdraw-screen.bmp","wb") || !file)return;
        const unsigned pitch=(width+3)&~3u;
        BITMAPFILEHEADER header{};
        BITMAPINFOHEADER info{};
        header.bfType=0x4d42;header.bfOffBits=sizeof(header)+sizeof(info)+1024;
        header.bfSize=header.bfOffBits+pitch*height;
        info.biSize=sizeof(info);info.biWidth=width;info.biHeight=-LONG(height);
        info.biPlanes=1;info.biBitCount=8;info.biClrUsed=256;
        DWORD bgra[256];
        for(unsigned n=0;n<256;++n)bgra[n]=((palette[n]&255)<<16)|(palette[n]&0xff00)|((palette[n]>>16)&255);
        fwrite(&header,sizeof(header),1,file);fwrite(&info,sizeof(info),1,file);fwrite(bgra,sizeof(bgra),1,file);
        const BYTE padding[3]{};
        for(unsigned y=0;y<height;++y)
        {fwrite(pixels+size_t(y)*width,1,width,file);fwrite(padding,1,pitch-width,file);}
        fclose(file);
    }
#endif
}
extern "C" LONG __cdecl TDrawNativeVulkanCommitStamp(void)
{
    const LONG stamp=InterlockedCompareExchange(&g_nativeCommitStamp,0,0);
    // The counter also covers reentrant surface flips while cnc-ddraw pumps
    // messages. Such a flip cannot make the outer commit look finished.
    return InterlockedCompareExchange(&g_nativeCommits,0,0)?stamp|1:stamp;
}
extern "C" void* __cdecl TDrawNativeVulkanOpen(HWND window,BOOL vsync)
{
    try
    {
        auto session=std::make_unique<NativeSession>(window,vsync);
        if(!session->device.Ready()){Log("VK-LIVE device initialization failed: %s",session->device.FailureReason());return nullptr;}
        TDrawDisplayBackendFallback(0);
        InterlockedExchange(&g_nativeVulkanActive,1);
        SyncHardwareCursorGate();
        InterlockedExchange(&g_backendMode,1);
        Log("VK-LIVE swapchain ready gpu=%s presentMode=%s vsync=%d",session->device.DeviceName(),session->device.PresentModeName(),vsync?1:0);
        return session.release();
    }
    catch(...){Log("VK-LIVE device initialization exception");return nullptr;}
}
extern "C" int __cdecl TDrawNativeVulkanWorld(void* opaque,const RECT* viewport,unsigned width,unsigned height)
{
    auto& session=*static_cast<NativeSession*>(opaque);
    if(!g_armed || !g_world || !g_sceneHardware || g_forceCPU)return NativeStockGuard();
    const LONG sceneEpoch=InterlockedCompareExchange(&g_nativeSceneEpoch,0,0);
    const DWORD now=GetTickCount();

    std::shared_ptr<const WorldFrame> frame;DWORD at=0;
    AcquireSRWLockShared(&g_mailboxLock);
    frame=g_worldFrame;at=g_worldAt;
    ReleaseSRWLockShared(&g_mailboxLock);
    // Match OpenGL OnSwap(): do not reject an already-captured immutable
    // WorldFrame because a background cursor/display lock bumped g_displayEpoch
    // after capture. Rejecting here without marking g_consumedFrame deadlocks
    // EARLY-COALESCE for 100 ms and halves VSync FPS with severe mouse stutter.
    if(!frame || frame->width!=width || frame->height!=height || now-at>1000 ||
        frame->nativeSceneEpoch!=sceneEpoch)
    {
        // Only hold the previous frame when the stock display surface is still
        // mid-commit or genuinely missing omitted models ((omitted&3)==1).
        // When (omitted&3)==3, ConfirmCPUFlip() has ALREADY completed a full CPU
        // stock frame (e.g. scrolling/dragging the minimap to an empty corner),
        // so present it immediately with zero earlyRetries.
        const LONG omitted=InterlockedCompareExchange(&g_displayOmitted,0,0);
        const bool incomplete=(TDrawNativeVulkanCommitStamp()&1)!=0 || (omitted&3)==1;
        if(incomplete && session.showingWorld && session.lastSceneEpoch==sceneEpoch &&
            now-session.lastWorldAt<500){++session.pacedEarlyRetries;return TDRAW_VK_RETRY;}
        session.showingWorld=false;
        return NativeStockGuard();
    }
    try
    {
        LARGE_INTEGER t0,t1,t2,freq;
        QueryPerformanceFrequency(&freq);
        QueryPerformanceCounter(&t0);
        const auto output=OutputExtent(*viewport);
        auto& plan=session.plan;
        if(!plan.Build(g_renderer,*frame,output,session.device.Limits()))
        {
            // Never tear down the live Vulkan swapchain for a single unsupported
            // or over-budget frame: degrade gracefully to stock on the same
            // swapchain so dense battles or toggling Hardware models cannot
            // trigger a mid-game OpenGL-on-Vulkan-HWND switch.
            if(++session.unsupportedLogs<=5 || session.unsupportedLogs%300==0)
                Log("VK-LIVE frame=%u fallback-to-stock reason=%s (Vulkan retained)",frame->frame,plan.failure);
#ifndef TADR_MODEL_TEST
            if(frame->clearHardwareCursorGen)TDrawDisplayRequestHardwareCursorClear(frame->clearHardwareCursorGen);
#endif
            return NativeStockGuard();
        }
        QueryPerformanceCounter(&t1);
        const TDrawVulkan::IndexedFrameView base{frame->indices.data(),reinterpret_cast<const uint32_t*>(FramePalette(*frame)),{width,height}};
        const TDrawVulkan::WorldLayers layers{plan.layers,plan.models,plan.atlas,plan.chunks.size()>1?&plan.chunks:nullptr};
        if(!g_sceneHardware || sceneEpoch!=InterlockedCompareExchange(&g_nativeSceneEpoch,0,0))
            return TDRAW_VK_RETRY;
        const uint32_t scaleFilter=static_cast<uint32_t>(TDrawDisplayScaleFilter());
        const auto result=session.device.Present(base,&layers,output,*viewport,scaleFilter);
        QueryPerformanceCounter(&t2);
        {
            const double planMs=(t1.QuadPart-t0.QuadPart)*1000.0/freq.QuadPart;
            const double presentMs=(t2.QuadPart-t1.QuadPart)*1000.0/freq.QuadPart;
            static unsigned vkStallLogs=0;
            if(planMs+presentMs>=250.0 && ++vkStallLogs<=20)
                Log("VK-LIVE STALL frame=%u planMs=%.1f presentMs=%.1f layers=%u models=%u chunks=%u result=%d",
                    frame->frame,planMs,presentMs,unsigned(plan.layers.size()),unsigned(plan.models.size()),
                    unsigned(plan.chunks.empty()?1:plan.chunks.size()),int(result));
        }
        if(result==TDrawVulkan::FrameResult::Retry){++session.pacedRetries;return TDRAW_VK_RETRY;}
        if(result!=TDrawVulkan::FrameResult::Presented)
        {
            Log("VK-LIVE model composition or presentation failed frame=%u",frame->frame);
            NativeFailed();return TDRAW_VK_FAILED;
        }
#ifndef TADR_MODEL_TEST
        if(frame->clearHardwareCursorGen)TDrawDisplayRequestHardwareCursorClear(frame->clearHardwareCursorGen);
#endif
        session.lastSceneEpoch=sceneEpoch;
        session.lastWorldAt=GetTickCount();
        session.showingWorld=true;
        const auto totals=SummarizeWorld(*frame);
        InterlockedExchange(&g_backendGood,1);
        InterlockedExchange(&g_consumedFrame,static_cast<LONG>(frame->frame));
        InterlockedExchange(&g_worldPercent,totals.total?LONG(100*totals.eligible/totals.total):0);
        InterlockedExchange(&g_nativeCount,totals.draws);
        InterlockedExchange(&g_replacedCount,totals.skipped);
        PresentedCounts(totals.draws,frame->subjects);
        const LONG epoch=InterlockedCompareExchange(&g_sessionEpoch,0,0);
        if(session.epoch!=epoch){session.epoch=epoch;session.worldFrames=session.pacedWorld=session.pacedRetries=session.pacedEarlyRetries=0;session.pacedPlanMs=session.pacedPresentMs=0;session.pacingAt=GetTickCount();}
        if(plan.chunks.size()>1 && (++session.multiChunkLogs<=5 || session.multiChunkLogs%300==0))
            Log("VK-LIVE multi-chunk frame=%u chunks=%u models=%u maxAtlas=%ux%u",
                frame->frame,unsigned(plan.chunks.size()),unsigned(plan.models.size()),plan.atlas.width,plan.atlas.height);
        if(++session.worldFrames<=3 || session.worldFrames%600==0)
            Log("VK-LIVE world epoch=%ld frame=%u order=%u models=%u originalsSkipped=%u atlas=%ux%u chunks=%u",
                epoch,frame->frame,unsigned(plan.layers.size()),unsigned(plan.models.size()),totals.skipped,plan.atlas.width,plan.atlas.height,unsigned(plan.chunks.empty()?1:plan.chunks.size()));
        ++session.pacedWorld;
        session.pacedPlanMs+=(t1.QuadPart-t0.QuadPart)*1000.0/freq.QuadPart;
        session.pacedPresentMs+=(t2.QuadPart-t1.QuadPart)*1000.0/freq.QuadPart;
        const DWORD now=GetTickCount(),elapsed=now-session.pacingAt;
        if(elapsed>=10000)
        {
            const double inv=session.pacedWorld?1.0/session.pacedWorld:0.0;
            Log("VK-LIVE pace epoch=%ld spanMs=%lu worldPresents=%u worldFps=%.1f retries=%u earlyRetries=%u avgPlanMs=%.2f avgPresentMs=%.2f latestPresentIntervalMs=%.2f",
                epoch,elapsed,session.pacedWorld,1000.0*session.pacedWorld/elapsed,session.pacedRetries,session.pacedEarlyRetries,session.pacedPlanMs*inv,session.pacedPresentMs*inv,g_lastPresentIntervalMs);
            session.pacingAt=now;session.pacedWorld=session.pacedRetries=session.pacedEarlyRetries=0;session.pacedPlanMs=session.pacedPresentMs=0;
        }
        return TDRAW_VK_PRESENTED;
    }
    catch(...){NativeFailed();Log("VK-LIVE world exception");return TDRAW_VK_FAILED;}
}
extern "C" int __cdecl TDrawNativeVulkanStock(void* opaque,const RECT* viewport,const BYTE* pixels,const DWORD* palette,unsigned width,unsigned height,LONG stamp)
{
    auto& session=*static_cast<NativeSession*>(opaque);
    if((stamp&1) || stamp!=TDrawNativeVulkanCommitStamp())return TDRAW_VK_RETRY;
    if(NativeStockGuard()==TDRAW_VK_RETRY)return TDRAW_VK_RETRY;
    try
    {
#ifdef TADR_DEBUG_PIPE
        SaveNativeSmokeScreen(pixels,palette,width,height);
#endif
        const TDrawVulkan::IndexedFrameView base{pixels,reinterpret_cast<const uint32_t*>(palette),{width,height}};
        const uint32_t scaleFilter=static_cast<uint32_t>(TDrawDisplayScaleFilter());
        const auto result=session.device.Present(base,nullptr,OutputExtent(*viewport),*viewport,scaleFilter);
        if(result==TDrawVulkan::FrameResult::Retry){++session.pacedRetries;return TDRAW_VK_RETRY;}
        if(result!=TDrawVulkan::FrameResult::Presented){NativeFailed();return TDRAW_VK_FAILED;}
#ifndef TADR_MODEL_TEST
        {
            const LONG clearStamp=InterlockedCompareExchange(&g_hwCursorClearStockStamp,0,0);
            if(clearStamp && static_cast<LONG>(stamp-clearStamp)>=0 &&
                InterlockedCompareExchange(&g_hwCursorClearStockStamp,0,clearStamp)==clearStamp)
            {
                const LONG gen=InterlockedExchange(&g_hwCursorClearStockGen,0);
                TDrawDisplayRequestHardwareCursorClear(gen);
            }
        }
#endif
        if(++session.stockFrames==1)Log("VK-LIVE first stock framebuffer %ux%u",width,height);
        if(session.showingWorld)
        {
            Log("VK-LIVE stock after world: models=%ld sceneEpoch=%ld",
                InterlockedCompareExchange(&g_sceneHardware,0,0),InterlockedCompareExchange(&g_nativeSceneEpoch,0,0));
            session.showingWorld=false;
        }
        InterlockedExchange(&g_backendMode,1);InterlockedExchange(&g_backendGood,1);InterlockedExchange(&g_forceCPU,0);
        InterlockedExchange(&g_worldPercent,0);InterlockedExchange(&g_replacedCount,0);InterlockedExchange(&g_nativeCount,0);
        PresentedCounts(0,InterlockedCompareExchange(&g_visibleCount,0,0));
        return TDRAW_VK_PRESENTED;
    }
    catch(...){NativeFailed();return TDRAW_VK_FAILED;}
}
extern "C" void __cdecl TDrawNativeVulkanClose(void* opaque)
{
    InterlockedExchange(&g_nativeVulkanActive,0);
    SyncHardwareCursorGate();
#ifndef TADR_MODEL_TEST
    InterlockedExchange(&g_hwCursorClearStockStamp,0);
    InterlockedExchange(&g_hwCursorClearStockGen,0);
    TDrawDisplayRequestHardwareCursorClear(0);
#endif
    delete static_cast<NativeSession*>(opaque);
    NativeFailed();
    InterlockedExchange(&g_backendMode,0);
    Log("VK-LIVE swapchain closed");
}
#endif

namespace HardwareFrameBridge
{
#if HARDWARE_RENDERER_ENABLE
    NativeFrameCommit::NativeFrameCommit(){InterlockedIncrement(&g_nativeCommits);}
    NativeFrameCommit::~NativeFrameCommit()
    {
        InterlockedExchangeAdd(&g_nativeCommitStamp,2);
        InterlockedDecrement(&g_nativeCommits);
    }
#endif
    void Configure()
    {
        InterlockedExchange(&g_backendMode,0);g_backendProbeStart=0;
#if TDRAW_MODEL_DIAGNOSTIC_LOG
        g_log=CreateFileA("tdraw-models.log",GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,NULL,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,NULL);
#endif
#if HARDWARE_RENDERER_ENABLE
        {
            TDrawDisplayCallbacks callbacks={sizeof(callbacks),TDRAW_OWNED_DISPLAY_ABI,&g_renderer,&OwnedBefore,&OwnedAfter};
            g_ownedGetStatistics=&TDrawOwnedBackendGetStatistics;
            if(!TDrawOwnedBackendConnect(&callbacks))
            {
                g_ownedGetStatistics=nullptr;
                Log("not armed=owned display provider refused ABI or owner");
                return;
            }
            g_ownedConnect=&TDrawOwnedBackendConnect;
        }
#else
        HMODULE self=nullptr;GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,reinterpret_cast<LPCSTR>(&Configure),&self);
        HMODULE backend=nullptr;
        if(!backend)backend=GetModuleHandleA("cnc-ddraw.dll");
        if(!backend)backend=GetModuleHandleA("ddraw.dll");
        auto connect=backend?reinterpret_cast<TDrawDisplayConnect>(GetProcAddress(backend,"TDrawOwnedBackendConnect")):nullptr;
        if(connect)
        {
            TDrawDisplayCallbacks callbacks={sizeof(callbacks),TDRAW_OWNED_DISPLAY_ABI,&g_renderer,&OwnedBefore,&OwnedAfter};
            g_ownedGetStatistics=reinterpret_cast<TDrawDisplayGetStatistics>(GetProcAddress(backend,"TDrawOwnedBackendGetStatistics"));
            if(!connect(&callbacks))
            {
                g_ownedGetStatistics=nullptr;
                Log("not armed=owned display provider refused ABI or owner");
                return;
            }
            g_ownedConnect=connect;
        }
        else
        {
        if(!backend || backend==self){Log("not armed=cnc-ddraw backend missing; tdraw is not a backend");return;}
        auto base=reinterpret_cast<BYTE*>(backend);auto dos=reinterpret_cast<IMAGE_DOS_HEADER*>(base);
        auto nt=reinterpret_cast<IMAGE_NT_HEADERS32*>(base+dos->e_lfanew);
        DWORD* slot=FindSwapSlot(base,nt->OptionalHeader.SizeOfImage);
        SwapProc original=reinterpret_cast<SwapProc>(GetProcAddress(GetModuleHandleA("gdi32.dll"),"SwapBuffers"));
        if(!slot || !original || *slot!=reinterpret_cast<DWORD>(original) || (reinterpret_cast<size_t>(slot)&3))
        {Log("not armed=SwapBuffers import guard refused");return;}
        DWORD protection;if(!VirtualProtect(slot,4,PAGE_READWRITE,&protection)){Log("not armed=IAT protection refused");return;}
        g_original=original;
        LONG before=InterlockedCompareExchange(reinterpret_cast<LONG*>(slot),reinterpret_cast<LONG>(&Swap),reinterpret_cast<LONG>(original));
        DWORD ignored;VirtualProtect(slot,4,protection,&ignored);
        if(before!=reinterpret_cast<LONG>(original)){Log("not armed=IAT changed concurrently");return;}
        g_swapSlot=slot;
        }
#endif
        InterlockedExchange(&g_armed,1);
        // Restart uses only the skeletal renderer. Old appearance INIs and the
        // old GPU-to-CPU adapter cannot activate any path in this build.
        g_show=0;g_mark=0;g_world=1;g_legacyUnits=0;g_allUnits=1;
#if TDRAW_MODEL_DIAGNOSTIC_LOG
        InterlockedExchange(&g_sceneCaptureEnabled,GetFileAttributesA("tdraw-models.capture")!=INVALID_FILE_ATTRIBUTES?1:0);
#else
        InterlockedExchange(&g_sceneCaptureEnabled,0);
#endif
        if(g_ownedConnect)Log("ARMED backend=owned-opengl connection=versioned-provider earlyCompleteFrames=1 stockFallback=1 noSwapImportPatch=1");
        else Log("ARMED backend=cnc-ddraw import=GDI32!SwapBuffers slot=%p action=owned RGBA frame with stock draw-command exclusions; bitmap displays supported; pageGuards=0",g_swapSlot);
    }
    void Shutdown()
    {
        InterlockedExchange(&g_armed,0);SaveCapturedScene();
        SyncHardwareCursorGate();
#if HARDWARE_RENDERER_ENABLE && !defined(TADR_MODEL_TEST)
        InterlockedExchange(&g_hwCursorClearStockStamp,0);
        InterlockedExchange(&g_hwCursorClearStockGen,0);
        g_hwCursorPendingClearLocal=false;g_hwCursorPendingClearGen=0;
        TDrawDisplayClearHardwareCursor();
#endif
        if(g_ownedConnect){g_ownedConnect(nullptr);g_ownedConnect=nullptr;g_ownedGetStatistics=nullptr;}
        if(g_swapSlot && g_original)
        {
            DWORD protection;
            if(VirtualProtect(g_swapSlot,4,PAGE_READWRITE,&protection))
            {
                InterlockedCompareExchange(reinterpret_cast<LONG*>(g_swapSlot),reinterpret_cast<LONG>(g_original),reinterpret_cast<LONG>(&Swap));
                DWORD ignored;VirtualProtect(g_swapSlot,4,protection,&ignored);
            }
            g_swapSlot=NULL;
        }
        CloseModelLog();
    }
    bool WantsUnit(const char* type,const void* identity)
    {
        if(!InterlockedCompareExchange(&g_armed,0,0))return false;
        DWORD now=GetTickCount();
        bool world=InterlockedCompareExchange(&g_world,0,0) && InterlockedCompareExchange(&g_sceneHardware,0,0);
        bool all=world && InterlockedCompareExchange(&g_allUnits,0,0);
        if((!InterlockedCompareExchange(&g_show,0,0) && !world) || (!all && _stricmp(type,"ARMCOM")))return false;
        if(all)g_selected=identity;
        if(!g_selected || now-g_selectedSeen>2000)g_selected=identity;
        if(identity!=g_selected)return false;
        g_selectedSeen=now;g_readyFrame=0;
        if(g_retainFrame)return false;
        if(world)
        {
            AcquireSRWLockShared(&g_mailboxLock);
            bool waiting=g_worldFrame &&
                static_cast<LONG>(g_worldFrame->frame)!=InterlockedCompareExchange(&g_consumedFrame,0,0) &&
                now-g_worldAt<100;
            ReleaseSRWLockShared(&g_mailboxLock);
            if(waiting
#if HARDWARE_RENDERER_ENABLE && !defined(TADR_MODEL_TEST)
                && !g_hwCursorPendingClearLocal
#endif
                )
            {
                // Decide before pose validation, background capture and the
                // stock command ledger; no observer gate is opened this frame.
                g_retainFrame=true;
                static unsigned skipped=0;
                if(++skipped<=3 || skipped%1000==0)Log("EARLY-COALESCE skipped=%u frame=%u nativeCapture=0 drawObservers=0",skipped,g_tracking.placement.frame);
                return false;
            }
        }
        if(!world && now-g_captureAt<16)return false;g_captureAt=now;return true;
    }
    void GameState(bool active)
    {
        LONG prior=InterlockedExchange(&g_sessionActive,active?1:0);if(prior==(active?1:0))return;
        Log("MODEL-SESSION state=%s epoch=%ld frame=%u tickMs=%lu",active?"begin":"end",
            InterlockedCompareExchange(&g_sessionEpoch,0,0),g_frameSequence,GetTickCount());
        if(active)
        {
            g_backendProbeStart=0;
#if HARDWARE_RENDERER_ENABLE
            if(!InterlockedCompareExchange(&g_nativeVulkanActive,0,0))
#endif
                InterlockedExchange(&g_backendMode,0);
            if(g_swapSlot || g_ownedConnect)InterlockedExchange(&g_armed,1);
#if HARDWARE_RENDERER_ENABLE && !defined(TADR_MODEL_TEST)
            g_dialogCursorActive=false;g_hwCursorPendingClearLocal=false;g_hwCursorPendingClearGen=0;g_hwCursorBackoffUntil=0;
#endif
            SyncHardwareCursorGate();
            return;
        }
        SceneHardware(false);g_tracking.active=false;g_tracking.subject=false;g_trackingThread=0;SyncWorldComposeGate();SyncHardwareCursorGate();
        simulationTiming={};
        g_frameOmitted=false;g_candidateReady=false;g_currentCandidate=false;g_retainFrame=false;g_fastRectGate.active=0;g_fastRectGate.gafFastActive=0;g_fastRectGate.retainGafActive=0;
        SaveCapturedScene();
        g_pendingSimulationAudit.reset();
        AcquireSRWLockExclusive(&g_mailboxLock);
        g_worldFrame.reset();g_pendingFrame.reset();g_mailbox.reset();g_placement=Placement();
        g_simulationAudit.reset();InterlockedExchange(&g_simulationAuditReady,0);
        ReleaseSRWLockExclusive(&g_mailboxLock);
#if HARDWARE_RENDERER_ENABLE && !defined(TADR_MODEL_TEST)
        g_dialogCursorActive=false;g_hwCursorPendingClearLocal=false;g_hwCursorPendingClearGen=0;g_hwCursorBackoffUntil=0;
        InterlockedExchange(&g_hwCursorClearStockStamp,0);
        InterlockedExchange(&g_hwCursorClearStockGen,0);
        TDrawDisplayClearHardwareCursor();
#endif
        RecycleLayers(g_layers);g_replayLayers.clear();g_recoveryOps.clear();g_ownedSubjects.clear();g_replacedSubjects.clear();g_visibleSubjects.clear();g_unitPackets.clear();
        g_stockNano.pixels=nullptr;g_stockNano.count=0;g_selected=nullptr;g_readyFrame=0;
        InterlockedExchange(&g_nativeCount,0);InterlockedExchange(&g_visibleCount,0);InterlockedExchange(&g_replacedCount,0);
        InterlockedIncrement(&g_sessionEpoch);
    }
    void SceneHardware(bool enabled)
    {
        const LONG state=enabled?1:0;
#if HARDWARE_RENDERER_ENABLE
        // Invalidate old world packets before enabling a new hardware interval.
        if(state!=InterlockedCompareExchange(&g_sceneHardware,0,0))InterlockedIncrement(&g_nativeSceneEpoch);
#ifndef TADR_MODEL_TEST
        if(!enabled)TDrawDisplayClearHardwareCursor();
#endif
#endif
        InterlockedExchange(&g_sceneHardware,state);
        SyncWorldComposeGate();
        SyncHardwareCursorGate();
    }
    bool RefreshUnit()
    {
        AcquireSRWLockExclusive(&g_mailboxLock);
        auto cached=g_unitPackets.find(g_selected);
        if(cached!=g_unitPackets.end())
        {g_mailbox=cached->second.unit.lock();g_serial=cached->second.serial;cached->second.seen=g_frameSequence;}
        else {g_mailbox.reset();g_readyFrame=0;}
        bool good=!!g_mailbox;if(!good)g_readyFrame=0;
        if(good){g_publishedAt=GetTickCount();g_readyFrame=g_tracking.placement.frame;}
        ReleaseSRWLockExclusive(&g_mailboxLock);
        return good;
    }
    bool Publish(Unit&& unit)
    {
        FlushStockNano();
        if(!Valid(unit))return false;
        AcquireSRWLockExclusive(&g_mailboxLock);
        auto cached=g_unitPackets.find(g_selected);
        auto previous=cached==g_unitPackets.end()?std::shared_ptr<const Unit>():cached->second.unit.lock();
        bool same=previous && Equal(*previous,unit);
        if(same){g_mailbox=cached->second.unit.lock();g_serial=cached->second.serial;cached->second.seen=g_frameSequence;}
        if(same){g_publishedAt=GetTickCount();g_readyFrame=g_tracking.placement.frame;}
        ReleaseSRWLockExclusive(&g_mailboxLock);
        if(same)return true;
        auto copy=std::make_shared<const Unit>(std::move(unit));
        static unsigned long long nextSerial=0;
        unsigned long long serial=++nextSerial;
        // Draw-thread cache allocation must not throw while the mailbox lock is held.
        g_unitPackets[g_selected]={copy,serial,g_frameSequence};
        while(g_unitPackets.size()>4096)
        {
            auto oldest=g_unitPackets.end();
            for(auto i=g_unitPackets.begin();i!=g_unitPackets.end();++i)
                if(i->first!=g_selected && (oldest==g_unitPackets.end() || i->second.seen<oldest->second.seen))oldest=i;
            if(oldest==g_unitPackets.end())break;g_unitPackets.erase(oldest);
        }
        AcquireSRWLockExclusive(&g_mailboxLock);g_mailbox=std::move(copy);g_serial=serial;
        g_publishedAt=GetTickCount();g_readyFrame=g_tracking.placement.frame;ReleaseSRWLockExclusive(&g_mailboxLock);
        if(nextSerial<=3)Log("CAPTURE identity=%p serial=%llu ownedPacket=1 thread=%lu",g_selected,g_serial,GetCurrentThreadId());
        return true;
    }
    void FrameComposing(const void* pixels,unsigned width,unsigned height,int pitch)
    {
        if(g_trackingThread && GetCurrentThreadId()!=g_trackingThread)return;
        g_pendingSimulationAudit.reset();
        StartProducerFrame();
        FlushStockNano();g_stockNano.pixels=nullptr;g_stockNano.count=0;
        g_surfaceLockTicks[0]=g_surfaceLockTicks[1]=g_surfaceLockTicks[2]=0;g_cpuSpriteProfile=CpuSpriteProfile();g_cpuMapBuildRemaining=256*1024;g_cpuSourceBuildRemaining=1024*1024;
        g_lightFrameStyle.reset();g_frameGrayTable.reset();g_independentLights=g_stockWorldSprites=g_stockWorldLights=0;g_independentLightPixels=g_stockWorldPixels=g_stockLightPixels=0;
        g_queuedPolygons=0;g_queuedPolygonBytes=0;
        g_earlyChecks=0;g_earlyDraws=0;g_poseOnlyDraws=0;g_cleanCacheDraws=0;
        g_battleSprites=g_battleModels=g_battleFlashes=g_battleFullPasses=g_battleFlashPasses=0;
        g_particleSprites=g_particleBatches=0;
        g_spriteStyles.clear();g_spriteStyleCount=0;g_layerLimitRejects=0;g_recoveryGeometryRemaining=16*1024*1024;g_candidate.recoveryGeometry.reset();g_ownershipReady=false;g_ownershipOutsideCanvas=false;g_ownershipLayers=0;g_emptyOverlapRejects=0;GpuModels::BeginRecoveryFrame();ModelCapture::BeginFrame();g_modelCaptureBegin=ModelCapture::Profile();QueryPerformanceCounter(&g_composeStart);g_composeCycleBegin=g_sceneCaptureEnabled?ComposeThreadCycles():0;g_nativePrepareMs=0;g_sourceHits=g_spriteDecodes=0;g_recoveryOps.clear();g_unitSnapshotMs=g_effectSnapshotMs=g_spriteSnapshotMs=0;g_overlayRecoveryMs=0;g_effectRasterizations=g_effectTileHits=0;g_recoveryMs=0;g_recoveryCalls=g_recoveryCaches=0;g_recoveryPixels=0;
        if(g_frameOmitted && g_tracking.active)InterlockedExchange(&g_forceCPU,1);
        g_frameOmitted=false;
        if(!InterlockedCompareExchange(&g_armed,0,0)){g_candidateReady=false;g_currentCandidate=false;g_tracking.active=false;SyncWorldComposeGate();return;}
        g_trackingThread=GetCurrentThreadId();
        g_composingEpoch=InterlockedCompareExchange(&g_displayEpoch,0,0);g_copiedEpoch=g_composingEpoch;
        memset(g_commandCounts,0,sizeof(g_commandCounts));memset(g_commandRejects,0,sizeof(g_commandRejects));
        g_candidateReady=false;g_pendingFrame.reset();g_retainFrame=false;g_readyFrame=0;g_fastRectGate.active=0;g_fastRectGate.gafFastActive=0;g_fastRectGate.retainGafActive=0;
        g_currentCandidate=false;g_layers.clear();g_replayLayers.clear();g_identifiedOverlay=false;g_subjectIdentity=nullptr;g_subjectBlits=0;
        g_visibleSubjects.clear();g_ownedSubjects.clear();g_replacedSubjects.clear();g_pieceOwned=false;g_pieceReplaced=false;g_pieceDepth=0;g_previewDrawing=false;g_nanoDrawing=false;g_nanoUnit.reset();g_nanoBatchUnit.reset();g_nanoTiles.clear();g_nanoPointCount=g_nanoAccepted=g_nanoBatches=0;
        g_layerVisits.clear();g_visit=0;g_layerBytes=0;
        g_tracking=Tracking();
        if(!pixels || !width || !height || width>8192 || height>8192 || pitch<static_cast<int>(width) || pitch>16384){SyncWorldComposeGate();return;}
        g_tracking.pixels=pixels;g_tracking.pitch=pitch;g_tracking.canvasWidth=width;g_tracking.canvasHeight=height;g_tracking.active=true;
        try
        {
            g_gridColumns=(width+LayerCellSize()-1)/LayerCellSize();g_gridRows=(height+LayerCellSize()-1)/LayerCellSize();
            g_layerGrid.resize(g_gridColumns*g_gridRows);for(auto& bucket:g_layerGrid)bucket.clear();
        }
        catch(...){g_tracking.active=false;g_gridColumns=g_gridRows=0;SyncWorldComposeGate();return;}
        SyncWorldComposeGate();
        try{size_t area=static_cast<size_t>(width)*height;if(InterlockedCompareExchange(&g_sceneHardware,0,0) && InterlockedCompareExchange(&g_world,0,0) && area<=16*1024*1024){
#ifdef TADR_MODEL_TEST
            if(!PackedWorldCoverage())g_ownershipMap.assign(area,0);else
#endif
            g_ownershipBits.Reset(width,height);g_ownershipReady=true;}}
        catch(...){g_ownershipReady=false;}
        g_tracking.placement.width=width;g_tracking.placement.height=height;g_tracking.placement.frame=++g_frameSequence;
        PrepareStockNano(pixels,width,height,pitch);
        if(g_frameSequence<=3)Log("COMPOSE frame=%u pixels=%p size=%ux%u pitch=%d",g_frameSequence,pixels,width,height,pitch);
    }
    void RecordEarlySubject(bool admitted,bool dirtyCache,bool poseOnly)
    {
        ++g_earlyChecks;
        if(!admitted)return;
        if(poseOnly)++g_poseOnlyDraws;
        else if(dirtyCache)++g_earlyDraws;
        else ++g_cleanCacheDraws;
    }
    void RecordCaptureCost(unsigned phase,LONGLONG ticks)
    {
        if(!TrackingActive())return;static LARGE_INTEGER frequency={};if(!frequency.QuadPart)QueryPerformanceFrequency(&frequency);
        double ms=ticks*1000.0/frequency.QuadPart;if(phase==0)g_unitSnapshotMs+=ms;else if(phase==1)g_effectSnapshotMs+=ms;else if(phase==2)g_nativePrepareMs+=ms;
    }
    void FrameLocked(const void* pixels,unsigned width,unsigned height,int pitch)
    {
        FlushStockNano();
        g_fastRectGate.retainGafActive=0;
        if(!TrackingActive())return;
        g_tracking.display=NULL;g_tracking.copied=false;g_tracking.copyFinished=false;
        if(!pixels || !width || !height || width>8192 || height>8192 || pitch<static_cast<int>(width) || pitch>16384)return;
        g_tracking.display=pixels;g_tracking.displayWidth=width;g_tracking.displayHeight=height;g_tracking.displayPitch=pitch;
        if(g_lockLogs++<3)Log("LOCK frame=%u pixels=%p size=%ux%u pitch=%d compositionRetained=1",g_tracking.placement.frame,pixels,width,height,pitch);
    }
    // Every layer by (tx,ty) and cut to mapped, both on the display the placement has the size of, and the grid anew.
    void MoveLayers(int tx,int ty,const RECT& mapped)
    {
        const Placement& p=g_tracking.placement;
        auto translate=[&](Layer& layer)
        {
            OffsetRect(&layer.rect,tx,ty);
            if(layer.lineColor>=0){layer.lineX0+=tx;layer.lineX1+=tx;layer.lineY0+=ty;layer.lineY1+=ty;}
            if(layer.gpuPolyColor>=0 || layer.gpuTexturedQuad)
            {
                const int verts=layer.gpuTexturedQuad?4:3;
                for(int k=0;k<verts;++k){layer.gpuQuadXY[k*2]+=static_cast<float>(tx);layer.gpuQuadXY[k*2+1]+=static_cast<float>(ty);}
            }
            RECT visible={},bounds={0,0,static_cast<LONG>(p.width),static_cast<LONG>(p.height)};
            if(!IntersectRect(&visible,&layer.rect,&mapped) || !IntersectRect(&visible,&visible,&bounds))visible={layer.rect.left,layer.rect.top,layer.rect.left,layer.rect.top};
            OffsetRect(&visible,-layer.rect.left,-layer.rect.top);layer.mask.Clip(visible,layer.unit->width);
        };
        if(g_currentCandidate || !InterlockedCompareExchange(&g_allUnits,0,0))translate(g_candidate);
        for(auto& layer:g_layers)translate(layer);
        g_candidate.width=p.width;g_candidate.height=p.height;
        g_gridColumns=(p.width+LayerCellSize()-1)/LayerCellSize();g_gridRows=(p.height+LayerCellSize()-1)/LayerCellSize();
        g_layerGrid.resize(g_gridColumns*g_gridRows);for(auto& bucket:g_layerGrid)bucket.clear();
        for(unsigned index=0;index<g_layers.size();++index)
        {
            const RECT& r=g_layers[index].rect;
            for(LONG gy=(std::max)(0L,r.top/LayerCellSize());gy<=(std::min)(static_cast<LONG>(g_gridRows-1),(r.bottom-1)/LayerCellSize());++gy)
                for(LONG gx=(std::max)(0L,r.left/LayerCellSize());gx<=(std::min)(static_cast<LONG>(g_gridColumns-1),(r.right-1)/LayerCellSize());++gx)g_layerGrid[gy*g_gridColumns+gx].push_back(index);
        }
    }
    // CopyScreenContext at the guarded final-present call copies source (x,y)
    // to destination. Both descriptors must correspond to this composition and
    // this successful display lock; a similar size/pitch is never sufficient.
    void ObserveFrameCopy(const void* destination,unsigned destinationWidth,unsigned destinationHeight,int destinationPitch,
                          const void* source,unsigned sourceWidth,unsigned sourceHeight,int sourcePitch,int x,int y)
    {
        FlushStockNano();g_stockNano.pixels=nullptr;g_stockNano.count=0;
        if(!TrackingActive() || !g_tracking.display || g_tracking.copied)return;
        if(!destination || !source || !sourceWidth || !sourceHeight || !destinationWidth || !destinationHeight ||
            sourceWidth>8192 || sourceHeight>8192 || destinationWidth>8192 || destinationHeight>8192 ||
            sourcePitch!=g_tracking.pitch || destinationPitch!=g_tracking.displayPitch ||
            x<-16384 || x>16384 || y<-16384 || y>16384)return;
        uintptr_t sb=reinterpret_cast<uintptr_t>(g_tracking.pixels),sp=reinterpret_cast<uintptr_t>(source);
        uintptr_t db=reinterpret_cast<uintptr_t>(g_tracking.display),dp=reinterpret_cast<uintptr_t>(destination);
        size_t sourceBytes=static_cast<size_t>(g_tracking.pitch)*g_tracking.placement.height;
        size_t displayBytes=static_cast<size_t>(g_tracking.displayPitch)*g_tracking.displayHeight;
        if(sp<sb || sp-sb>=sourceBytes || dp<db || dp-db>=displayBytes)
        {
            if(g_copyLogs++<3)Log("COPY refused frame=%u source=%p composed=%p destination=%p locked=%p",g_tracking.placement.frame,source,g_tracking.pixels,destination,g_tracking.display);
            return;
        }
        int sourceX=static_cast<int>((sp-sb)%sourcePitch),sourceY=static_cast<int>((sp-sb)/sourcePitch);
        int destinationX=static_cast<int>((dp-db)%destinationPitch),destinationY=static_cast<int>((dp-db)/destinationPitch);
        if(static_cast<unsigned>(sourceX)>=g_tracking.placement.width || static_cast<unsigned>(sourceY)>=g_tracking.placement.height ||
            static_cast<unsigned>(destinationX)>=g_tracking.displayWidth || static_cast<unsigned>(destinationY)>=g_tracking.displayHeight ||
            sourceWidth>g_tracking.placement.width-sourceX || sourceHeight>g_tracking.placement.height-sourceY ||
            destinationWidth>g_tracking.displayWidth-destinationX || destinationHeight>g_tracking.displayHeight-destinationY)return;
        RECT sourceBounds={sourceX,sourceY,sourceX+static_cast<LONG>(sourceWidth),sourceY+static_cast<LONG>(sourceHeight)};
        RECT copyBounds={sourceX-x,sourceY-y,sourceX-x+static_cast<LONG>(destinationWidth),sourceY-y+static_cast<LONG>(destinationHeight)};
        RECT copied={},rect={};
        int tx=destinationX+x-sourceX,ty=destinationY+y-sourceY;
        Placement& p=g_tracking.placement;
        const RECT priorRect=p.rect;
        bool visible=IntersectRect(&copied,&sourceBounds,&copyBounds) && p.valid && IntersectRect(&rect,&p.rect,&copied);
        if(visible)OffsetRect(&rect,tx,ty);
        p.valid=visible;if(visible)p.rect=rect;
        p.width=g_tracking.displayWidth;p.height=g_tracking.displayHeight;g_tracking.copied=true;g_tracking.copyX=tx;g_tracking.copyY=ty;g_fastRectGate.active=0;g_fastRectGate.gafFastActive=0;g_fastRectGate.retainGafActive=0;
        if(g_candidateReady)
        {
            if(!visible)
            {RecoverSoftware();g_candidateReady=false;g_currentCandidate=false;g_layers.clear();g_replayLayers.clear();}
            else
            {
                // CopyScreenContext uses destination placement (x,y). Screen
                // shake and subviews translate/crop the entire model ledger too.
                g_tracking.copyX=tx;g_tracking.copyY=ty;
                const bool identityCopy=!g_currentCandidate && InterlockedCompareExchange(&g_allUnits,0,0) &&
                    tx==0 && ty==0 && p.width==g_tracking.canvasWidth && p.height==g_tracking.canvasHeight &&
                    copied.left<=0 && copied.top<=0 && copied.right>=static_cast<LONG>(p.width) && copied.bottom>=static_cast<LONG>(p.height) &&
                    priorRect.left>=0 && priorRect.top>=0 && priorRect.right<=static_cast<LONG>(p.width) && priorRect.bottom<=static_cast<LONG>(p.height);
                if(identityCopy)
                {
                    g_candidate.width=p.width;g_candidate.height=p.height;
                }
                else
                {
                    RECT mapped=copied;OffsetRect(&mapped,tx,ty);
                    MoveLayers(tx,ty,mapped);
                }
            }
        }
        if(g_copyLogs++<3)Log("COPY matched frame=%u source=%p destination=%p offset=(%d,%d) selected=%u",p.frame,source,destination,x,y,p.valid);
    }
    // The tracked display's picture has been cut out of it at (left,top) and put on another surface, which is what
    // the player sees: the layers go with it, and what is drawn from here on is drawn there.
    void ObserveDisplayCrop(const void* display,const void* pixels,unsigned width,unsigned height,int pitch,int left,int top)
    {
        FlushStockNano();g_stockNano.pixels=nullptr;g_stockNano.count=0;
        if(!TrackingActive())return;
        if(!g_tracking.copied || !g_tracking.copyFinished || display!=g_tracking.display || !pixels || !width || !height || left<0 || top<0 || pitch<static_cast<int>(width) || pitch>16384 ||
            left+width>g_tracking.displayWidth || top+height>g_tracking.displayHeight)
        {RejectCandidate("display-crop");return;}
        g_tracking.display=pixels;g_tracking.displayWidth=width;g_tracking.displayHeight=height;g_tracking.displayPitch=pitch;
        g_tracking.copyX-=left;g_tracking.copyY-=top;
        Placement& p=g_tracking.placement;p.width=width;p.height=height;
        const RECT all={0,0,static_cast<LONG>(width),static_cast<LONG>(height)};
        OffsetRect(&p.rect,-left,-top);p.valid=IntersectRect(&p.rect,&p.rect,&all) && p.valid;
        if(g_candidateReady)MoveLayers(-left,-top,all);
        SyncFastRectGate();
    }
    void BeginSubject(const void* identity)
    {
        FlushStockNano();
        if(!TrackingActive())return;
        if(identity!=g_subjectIdentity){g_subjectIdentity=identity;g_subjectBlits=0;g_subjectBounds={};}
        g_tracking.subject=identity && (identity==g_selected || InterlockedCompareExchange(&g_allUnits,0,0));
        if(g_tracking.subject)g_fastRectGate.gafFastActive=0;
    }
    void EndSubject()
    {
        if(!TrackingActive())return;
        if(InterlockedCompareExchange(&g_allUnits,0,0) && g_currentCandidate)
        {
            try
            {
                unsigned index=static_cast<unsigned>(g_layers.size());
                auto subject=g_replayLayers.emplace(g_candidate.identity,index);
                if(g_candidate.unit->skinned && (!subject.second || g_identifiedOverlay || !g_candidate.identity))
                    for(auto& old:g_layers)if(old.identity==g_candidate.identity)old.draw=false;
                g_layers.push_back(std::move(static_cast<Layer&>(g_candidate)));g_layerVisits.push_back(0);IncludeLatestOwnership();
                subject.first->second=index;
                const auto& layer=g_layers.back();g_layerBytes+=layer.cpuSkipped?NativeMaskCharge(layer.unit->width,layer.unit->height):layer.background.size()+layer.mask.size();
                auto own=[&](auto&& self,const Unit& u)->void{if(u.identityToken)g_ownedSubjects.insert(u.identityToken);for(const auto& child:u.attached)self(self,*child.unit);};
                if(layer.unit->skinned){g_ownedSubjects.insert(reinterpret_cast<uintptr_t>(layer.identity));own(own,*layer.unit);}
                RECT owned=LayerCoverageBounds(layer);
                for(LONG y=(std::max)(0L,owned.top/LayerCellSize());y<=(std::min)(static_cast<LONG>(g_gridRows-1),(owned.bottom-1)/LayerCellSize());++y)
                    for(LONG x=(std::max)(0L,owned.left/LayerCellSize());x<=(std::min)(static_cast<LONG>(g_gridColumns-1),(owned.right-1)/LayerCellSize());++x)g_layerGrid[y*g_gridColumns+x].push_back(index);
                g_currentCandidate=false;g_candidateReady=true;SyncFastRectGate();
            }
            catch(...){RejectCandidate("native-layer-allocation");}
        }
        g_tracking.subject=false;
        g_subjectIdentity=nullptr;
        SyncFastRectGate();
    }
    void FlushStockNanoIfOverlaps(const RECT& bounds)
    {
        if(!g_stockNano.count)return;
        if(bounds.right<=g_stockNano.dirtyMinX || bounds.left>=g_stockNano.dirtyMaxX ||
            bounds.bottom<=g_stockNano.dirtyMinY || bounds.top>=g_stockNano.dirtyMaxY)return;
        if(g_stockNano.tiles && g_stockNano.columns && g_stockNano.height)
        {
            const LONG cx0=(std::max)(0L,bounds.left)>>4;
            const LONG cy0=(std::max)(0L,bounds.top)>>4;
            const LONG cx1=(std::min)(static_cast<LONG>(g_stockNano.columns)-1,(bounds.right-1)>>4);
            const LONG cy1=(std::min)(static_cast<LONG>((g_stockNano.height+15)/16)-1,(bounds.bottom-1)>>4);
            if(cx0<=cx1 && cy0<=cy1 && static_cast<size_t>(cx1-cx0+1)*(cy1-cy0+1)<=64)
            {
                bool hit=false;
                for(LONG ty=cy0;ty<=cy1 && !hit;++ty)
                {
                    const unsigned row=static_cast<unsigned>(ty)*g_stockNano.columns;
                    for(LONG tx=cx0;tx<=cx1;++tx)
                        if(g_stockNano.tiles[row+static_cast<unsigned>(tx)].epoch==g_stockNano.epoch){hit=true;break;}
                }
                if(!hit)return;
            }
        }
        FlushStockNano();
    }
    const volatile LONG* DrawCommandGate(){return &g_candidateReady;}
    const volatile LONG* RetainedCommandGate(){return &g_retainFrame;}
    const volatile LONG* WorldComposeGate(){return &g_worldComposeGate;}
    NativeSolidRectDispatch::State* FastRectGate(){return &g_fastRectGate;}
    bool OwnDirectPiece(){return (g_pieceOwned || g_previewDrawing || g_nanoDrawing) && TrackingActive() && !g_tracking.copied;}
    const DWORD* CurrentLayerPalette()
    {
        for(auto it=g_layers.rbegin();it!=g_layers.rend();++it)
            if(it->unit && !it->hasLineRgba)return it->unit->palette;
        if(g_lastFramePaletteValid)return g_lastFramePalette;
        return !g_layers.empty() && g_layers.back().unit?g_layers.back().unit->palette:g_lastFramePalette;
    }
    const Unit* CurrentPaletteUnit()
    {
        for(auto it=g_layers.rbegin();it!=g_layers.rend();++it)
            if(it->unit && !it->hasLineRgba)return it->unit.get();
        if(g_candidateReady && g_candidate.unit && !g_candidate.hasLineRgba)return g_candidate.unit.get();
        return nullptr;
    }
    bool BeginNanoLegacy(const void* pixels,int pitch,const RECT& clip,const RECT& input,BYTE color)
    {
        if(!HasCandidate() || g_tracking.copied || g_currentCandidate || g_layers.empty() || !HasLayerRoom() || pixels!=g_tracking.pixels || pitch!=g_tracking.pitch || input.right-input.left!=2 || input.bottom-input.top!=2)return false;
        RECT visible={},bounds={clip.left,clip.top,clip.right+1,clip.bottom+1};
        RECT frame={0,0,static_cast<LONG>(g_tracking.canvasWidth),static_cast<LONG>(g_tracking.canvasHeight)};
        if(!IntersectRect(&visible,&input,&bounds) || !IntersectRect(&visible,&visible,&frame))return false;
        if(!g_nanoUnit)
        {
            auto unit=std::make_shared<Unit>();unit->width=unit->height=2;unit->stockSurfaces=false;unit->skinned=OverlaySkeleton();
            memcpy(unit->palette,CurrentLayerPalette(),sizeof(unit->palette));g_nanoUnit=unit;
        }
        Layer point;if(!g_particlePool.empty()){point=std::move(g_particlePool.back());g_particlePoolBytes-=std::min(g_particlePoolBytes,LayerStorage(point));g_particlePool.pop_back();}
        point.rect=input;point.unit=g_nanoUnit;point.draw=true;point.cpuSkipped=false;point.counted=false;point.nano=color;point.background.assign(4,0);point.mask.assign(4,0);
        for(LONG y=visible.top;y<visible.bottom;++y)for(LONG x=visible.left;x<visible.right;++x)
        {size_t at=(y-input.top)*2+x-input.left;point.background[at]=static_cast<const BYTE*>(pixels)[static_cast<size_t>(y)*pitch+x];point.mask[at]=255;}
        unsigned index=static_cast<unsigned>(g_layers.size());g_layers.push_back(std::move(point));g_layerVisits.push_back(0);IncludeLatestOwnership();g_layerBytes+=8;
        for(LONG gy=visible.top/LayerCellSize();gy<=(visible.bottom-1)/LayerCellSize();++gy)for(LONG gx=visible.left/LayerCellSize();gx<=(visible.right-1)/LayerCellSize();++gx)g_layerGrid[gy*g_gridColumns+gx].push_back(index);
        g_nanoDrawing=true;return true;
    }
    bool BeginNano(const void* pixels,int pitch,const RECT& clip,const RECT& input,BYTE color)
    {
        if(!NanoBatching())return BeginNanoLegacy(pixels,pitch,clip,input,color);
        if(!HasCandidate() || g_tracking.copied || g_currentCandidate || g_layers.empty() || pixels!=g_tracking.pixels || pitch!=g_tracking.pitch ||
            static_cast<int64_t>(input.right)-input.left!=2 || static_cast<int64_t>(input.bottom)-input.top!=2 || g_nanoPointCount>=262140)return false;
        RECT visible={},bounds={clip.left,clip.top,clip.right+1,clip.bottom+1};
        RECT canvas={0,0,static_cast<LONG>(g_tracking.canvasWidth),static_cast<LONG>(g_tracking.canvasHeight)};
        if(!IntersectRect(&visible,&input,&bounds) || !IntersectRect(&visible,&visible,&canvas))return false;
        if(g_layers.back().nano<0)g_nanoTiles.clear();
        if(!g_nanoBatchUnit){auto unit=std::make_shared<Unit>();unit->width=unit->height=16;unit->stockSurfaces=false;unit->skinned=OverlaySkeleton();memcpy(unit->palette,CurrentLayerPalette(),sizeof(unit->palette));g_nanoBatchUnit=unit;}
        // Disjoint 16-pixel tiles commute, but every point within a tile retains
        // painter order. Split crossing dots into exact source-pixel masks.
        for(LONG ty=visible.top/16;ty<=(visible.bottom-1)/16;++ty)for(LONG tx=visible.left/16;tx<=(visible.right-1)/16;++tx)
        {
            unsigned key=static_cast<unsigned>(ty)*512+tx,index=0;unsigned& known=g_nanoTiles.Slot(key);
            if(known==~0u)
            {
                if(!HasLayerRoom() || g_layerBytes+1024>64*1024*1024){g_nanoTiles.clear();return false;}
                Layer point;if(!g_particlePool.empty()){point=std::move(g_particlePool.back());g_particlePoolBytes-=std::min(g_particlePoolBytes,LayerStorage(point));g_particlePool.pop_back();}
                point.nanoPoints.clear();point.rect={tx*16,ty*16,tx*16+16,ty*16+16};point.unit=g_nanoBatchUnit;point.draw=true;point.cpuSkipped=false;point.counted=false;point.nano=0;
                point.background.assign(256,0);point.mask.assign(256,0);point.softwarePixels.assign(256,0);point.softwareMask.assign(256,0);
                index=static_cast<unsigned>(g_layers.size());g_layers.push_back(std::move(point));g_layerVisits.push_back(0);g_layerBytes+=1024;
                known=index;++g_nanoBatches;
                g_layerGrid[(ty*16/LayerCellSize())*g_gridColumns+tx*16/LayerCellSize()].push_back(index);
            }else index=known;
            auto& layer=g_layers[index];NanoPoint point;point.x=input.left-layer.rect.left;point.y=input.top-layer.rect.top;point.color=color;
            RECT portion={};if(!IntersectRect(&portion,&visible,&layer.rect))continue;
            for(LONG y=portion.top;y<portion.bottom;++y)for(LONG x=portion.left;x<portion.right;++x)
            {
                size_t at=static_cast<size_t>(y-layer.rect.top)*16+x-layer.rect.left;
                if(!layer.mask[at])layer.background[at]=static_cast<const BYTE*>(pixels)[static_cast<size_t>(y)*pitch+x];
                layer.mask[at]=255;layer.softwareMask[at]=255;layer.softwarePixels[at]=color;point.bits|=1u<<((y-input.top)*2+x-input.left);
            }
            layer.nanoPoints.push_back(point);++g_nanoPointCount;
            if(g_ownershipLayers+1==g_layers.size())IncludeLatestOwnership();else SetOwnershipRect(portion,255);
        }
        ++g_nanoAccepted;g_nanoDrawing=true;return true;
    }
    void EndNano(){g_nanoDrawing=false;}
    bool DrawNano(const void* pixels,int pitch,const RECT& clip,const RECT& input,BYTE color)
    {
        if(!InterlockedCompareExchange(&g_sceneHardware,0,0) || !InterlockedCompareExchange(&g_backendGood,0,0) || InterlockedCompareExchange(&g_forceCPU,0,0))return false;
        if(!BeginNano(pixels,pitch,clip,input,color))return false;
        RECT visible={},allowed={clip.left,clip.top,clip.right+1,clip.bottom+1};
        RECT canvas={0,0,static_cast<LONG>(g_tracking.canvasWidth),static_cast<LONG>(g_tracking.canvasHeight)};
        if(IntersectRect(&visible,&input,&allowed) && IntersectRect(&visible,&visible,&canvas))
            for(LONG y=visible.top;y<visible.bottom;++y)for(LONG x=visible.left;x<visible.right;++x)
                const_cast<BYTE*>(static_cast<const BYTE*>(pixels))[static_cast<size_t>(y)*pitch+x]=color;
        EndNano();return true;
    }
    const volatile LONG* StockNanoCandidateGate(){return &g_candidateReady;}
    StockNanoTile* StockNanoDirtyTile(unsigned key)
    {
        auto& tile=g_stockNano.tiles[key];
        if(tile.epoch!=g_stockNano.epoch)
        {
            if(g_stockNano.count>=g_stockNano.capacity)return nullptr;
            for(auto& row:tile.rows)row=0;
            tile.epoch=g_stockNano.epoch;
            const LONG tx=static_cast<LONG>((key%g_stockNano.columns)*16);
            const LONG ty=static_cast<LONG>((key/g_stockNano.columns)*16);
            if(g_stockNano.count==0)
            {
                g_stockNano.dirtyMinX=tx;g_stockNano.dirtyMinY=ty;
                g_stockNano.dirtyMaxX=tx+16;g_stockNano.dirtyMaxY=ty+16;
            }
            else
            {
                if(tx<g_stockNano.dirtyMinX)g_stockNano.dirtyMinX=tx;
                if(ty<g_stockNano.dirtyMinY)g_stockNano.dirtyMinY=ty;
                if(tx+16>g_stockNano.dirtyMaxX)g_stockNano.dirtyMaxX=tx+16;
                if(ty+16>g_stockNano.dirtyMaxY)g_stockNano.dirtyMaxY=ty+16;
            }
            g_stockNano.dirty[g_stockNano.count++]=key;
            ++g_stockNano.profile.tiles;
        }
        return &tile;
    }
    DWORD __stdcall WriteStockNano(const DWORD* arguments)
    {
        // Dedicated gate preserves engine registers and full FP/SIMD state.
        // The per-dot path allocates nothing and never reconstructs a model.
        if(!g_candidateReady || !g_tracking.active || g_tracking.copied || g_retainFrame || g_currentCandidate ||
            !g_armed || !g_sceneHardware || !g_backendGood || g_forceCPU || __readfsdword(0x24)!=g_trackingThread || !g_stockNano.pixels)return 0;
        __try
        {
            if(!arguments || !arguments[0] || !arguments[1])return 0;
            const auto& target=*reinterpret_cast<const NativeStockDraws::Target*>(arguments[0]);const RECT& dot=*reinterpret_cast<const RECT*>(arguments[1]);
            if(target.pixels!=g_stockNano.pixels || target.pitch!=g_stockNano.pitch || target.width<1 || target.height<1 ||
                static_cast<unsigned>(target.width)>g_stockNano.width || static_cast<unsigned>(target.height)>g_stockNano.height ||
                target.clip.left<0 || target.clip.top<0 || target.clip.right>=target.width || target.clip.bottom>=target.height ||
                target.clip.left>target.clip.right || target.clip.top>target.clip.bottom ||
                dot.left< -1 || dot.top< -1 || dot.left>=target.width || dot.top>=target.height || dot.right!=dot.left+1 || dot.bottom!=dot.top+1)return 0;
            LONG left=dot.left<target.clip.left?target.clip.left:dot.left,top=dot.top<target.clip.top?target.clip.top:dot.top;
            LONG right=dot.right>target.clip.right?target.clip.right:dot.right,bottom=dot.bottom>target.clip.bottom?target.clip.bottom:dot.bottom;
            if(left>right || top>bottom)return 0;
            BYTE color=static_cast<BYTE>(arguments[2]);
            const unsigned key=(static_cast<unsigned>(top)>>4)*g_stockNano.columns+(static_cast<unsigned>(left)>>4);
            auto* pixels=const_cast<BYTE*>(g_stockNano.pixels);
            const int pitch=g_stockNano.pitch;
            if(((left^right)|(top^bottom))<16)
            {
                // Most clipped or full 2x2 dots touch just one ownership tile.
                auto* tile=StockNanoDirtyTile(key);
                if(!tile)return 0;
                const WORD mask=static_cast<WORD>((1u<<(left&15))|(1u<<(right&15)));
                tile->rows[top&15]|=mask;
                tile->rows[bottom&15]|=mask;
                BYTE* row=pixels+static_cast<size_t>(top)*pitch;
                row[left]=color;row[right]=color;
                if(top!=bottom){row+=pitch;row[left]=color;row[right]=color;}
            }
            else
            {
                for(LONG y=top;y<=bottom;++y)for(LONG x=left;x<=right;++x)
                {
                    const unsigned index=(static_cast<unsigned>(y)>>4)*g_stockNano.columns+(static_cast<unsigned>(x)>>4);
                    auto* tile=StockNanoDirtyTile(index);
                    if(!tile)return 0;
                    tile->rows[y&15]|=static_cast<WORD>(1u<<(x&15));
                    pixels[static_cast<size_t>(y)*pitch+x]=color;
                }
            }
            ++g_stockNano.profile.dots;return 1;
        }
        __except(EXCEPTION_EXECUTE_HANDLER){return 0;}
    }
    bool WorldCompositionTarget(const void* pixels,int pitch)
    {
        if(!TrackingActive() || g_tracking.copied || !pixels || pitch!=g_tracking.pitch)return false;
        uintptr_t base=reinterpret_cast<uintptr_t>(g_tracking.pixels),target=reinterpret_cast<uintptr_t>(pixels);
        return base && target>=base && target-base<static_cast<size_t>(pitch)*g_tracking.canvasHeight;
    }
    bool TryCpuWorldSprite(const void* pixels,int pitch,const RECT& clip,int x,int y,unsigned width,unsigned height,const BYTE* data,BYTE key,bool compressed,int remapRow,bool allowOwnedOverlap)
    {
        if(!HasCandidate() || g_tracking.copied || g_retainFrame || OwnDirectPiece() || g_currentCandidate || !WorldEnabled() ||
            !InterlockedCompareExchange(&g_sceneHardware,0,0) || !InterlockedCompareExchange(&g_backendGood,0,0) || InterlockedCompareExchange(&g_forceCPU,0,0) ||
            pixels!=g_tracking.pixels || pitch!=g_tracking.pitch || !width || !height || width>(compressed?2048u:8192u) || height>(compressed?2048u:8192u) || static_cast<size_t>(width)*height>(compressed?1024u*1024:4u*1024*1024) ||
            x< -16384 || y< -16384 || x>16384 || y>16384 || remapRow< -1 || remapRow>31)return false;
        if(clip.left<0 || clip.top<0 || clip.right>=static_cast<LONG>(g_tracking.canvasWidth) || clip.bottom>=static_cast<LONG>(g_tracking.canvasHeight))return false;
        if(remapRow>=0)++g_cpuSpriteProfile.remapDraws;else if(compressed)++g_cpuSpriteProfile.rleDraws;else ++g_cpuSpriteProfile.rawDraws;
        if(remapRow>=0 && !compressed)return false;
        RECT input={x,y,x+static_cast<LONG>(width),y+static_cast<LONG>(height)},allowed={clip.left,clip.top,clip.right+1,clip.bottom+1},visible={},canvas={0,0,static_cast<LONG>(g_tracking.canvasWidth),static_cast<LONG>(g_tracking.canvasHeight)};
        if(clip.left< -16384 || clip.top< -16384 || clip.right>16384 || clip.bottom>16384 || !IntersectRect(&visible,&input,&allowed) || !IntersectRect(&visible,&visible,&canvas))return false;
        allowOwnedOverlap=allowOwnedOverlap && MayOverlap(pixels,pitch,visible.left,visible.top,visible.right,visible.bottom);
        if(!allowOwnedOverlap && (static_cast<size_t>(width)*height<1024 || static_cast<size_t>(visible.right-visible.left)*(visible.bottom-visible.top)<1024))return false;
        if(compressed && remapRow<0 && !allowOwnedOverlap)
        {
            auto known=g_spriteSources.find(data);
            if(known!=g_spriteSources.end() && known->second.width==width && known->second.height==height && known->second.compressed && known->second.encoding.size()<static_cast<size_t>(width)*height/4){++g_cpuSpriteProfile.simpleRleKept;return false;}
        }
        if(!compressed)
        {
            uintptr_t first=reinterpret_cast<uintptr_t>(data),world=reinterpret_cast<uintptr_t>(pixels);size_t area=static_cast<size_t>(width)*height,worldSize=static_cast<size_t>(pitch)*g_tracking.canvasHeight;
            if(!first || first>~uintptr_t(0)-area || (first<world+worldSize && first+area>world))return false;
            LARGE_INTEGER begin;QueryPerformanceCounter(&begin);
            bool overlap=MayOverlap(pixels,pitch,visible.left,visible.top,visible.right,visible.bottom);
            if(overlap && !allowOwnedOverlap && area<=1024*1024){++g_cpuSpriteProfile.overlapRejected;g_cpuSpriteProfile.checkMs+=Since(begin);return false;}
            RECT local=visible;OffsetRect(&local,-x,-y);size_t size=static_cast<size_t>(local.right-local.left)*(local.bottom-local.top);
            try{if(g_cpuRawScratch.capacity()<size){std::vector<BYTE> larger(size);g_cpuRawScratch.swap(larger);}else g_cpuRawScratch.resize(size);}catch(...){return false;}
            if(!SnapshotCpuRows(data,width,local,g_cpuRawScratch.data())){++g_cpuSpriteProfile.sourceRejected;g_cpuSpriteProfile.checkMs+=Since(begin);return false;}
            if(overlap)ObserveImageWrite(pixels,pitch,clip,x,y,width,height,data,key,false,false);
            g_cpuSpriteProfile.checkMs+=Since(begin);QueryPerformanceCounter(&begin);RECT packed={0,0,local.right-local.left,local.bottom-local.top};
            CpuKeyedCopy(g_cpuRawScratch.data(),g_cpuRawScratch.data(),packed.right,key,const_cast<BYTE*>(static_cast<const BYTE*>(pixels))+static_cast<size_t>(visible.top)*pitch+visible.left,pitch,packed);
            g_cpuSpriteProfile.drawMs+=Since(begin);g_cpuSpriteProfile.pixels+=size;++g_cpuSpriteProfile.keyed;++g_cpuSpriteProfile.raw;return true;
        }
        LARGE_INTEGER begin;QueryPerformanceCounter(&begin);
        bool overlap=MayOverlap(pixels,pitch,visible.left,visible.top,visible.right,visible.bottom);
        if(overlap && remapRow<0 && !allowOwnedOverlap){++g_cpuSpriteProfile.overlapRejected;g_cpuSpriteProfile.checkMs+=Since(begin);return false;}
        auto source=g_spriteSources.find(data);std::shared_ptr<const Sprite> owned;
        if(source!=g_spriteSources.end())
        {
            const auto& entry=source->second;owned=entry.sprite.lock();
            if(!owned || entry.width!=width || entry.height!=height || entry.key!=key || entry.compressed!=compressed || !SourceMatches(data,entry,*owned))owned.reset();
        }
        if(!owned)
        {
            ++g_cpuSpriteProfile.sourceMiss;size_t area=static_cast<size_t>(width)*height;
            if(area>g_cpuSourceBuildRemaining){g_cpuSpriteProfile.checkMs+=Since(begin);return false;}g_cpuSourceBuildRemaining-=area;
            owned=OwnSprite(width,height,key,data,true);source=g_spriteSources.find(data);
        }
        if(!owned || source==g_spriteSources.end() || !source->second.cpuExact){++g_cpuSpriteProfile.sourceRejected;g_cpuSpriteProfile.checkMs+=Since(begin);return false;}
        auto& entry=source->second;uintptr_t first=reinterpret_cast<uintptr_t>(data),world=reinterpret_cast<uintptr_t>(pixels);size_t bytes=entry.encoding.size(),worldSize=static_cast<size_t>(pitch)*g_tracking.canvasHeight;
        if(first>~uintptr_t(0)-bytes || (first<world+worldSize && first+bytes>world)){++g_cpuSpriteProfile.sourceRejected;g_cpuSpriteProfile.checkMs+=Since(begin);return false;}
        if(remapRow<0 && !allowOwnedOverlap && entry.encoding.size()<owned->pixels.size()/4){++g_cpuSpriteProfile.simpleRleKept;g_cpuSpriteProfile.checkMs+=Since(begin);return false;}
        entry.seen=++g_sourceClock;g_sourceAge.splice(g_sourceAge.begin(),g_sourceAge,entry.age);
        const BYTE* output=owned->pixels.data();
        if(remapRow>=0)
        {
            std::array<BYTE,256> row;if(!ModelCapture::CopyLightRow(remapRow,row)){g_cpuSpriteProfile.checkMs+=Since(begin);return false;}
            output=CpuMappedPixels(owned,row);if(!output){g_cpuSpriteProfile.checkMs+=Since(begin);return false;}
        }
        if(overlap)ObserveRemappedSpriteWrite(pixels,pitch,clip,x,y,width,height,data,key);
        g_cpuSpriteProfile.checkMs+=Since(begin);QueryPerformanceCounter(&begin);
        RECT local=visible;OffsetRect(&local,-x,-y);
        CpuKeyedCopy(owned->pixels.data(),output,width,key,const_cast<BYTE*>(static_cast<const BYTE*>(pixels))+static_cast<size_t>(visible.top)*pitch+visible.left,pitch,local);
        g_cpuSpriteProfile.drawMs+=Since(begin);g_cpuSpriteProfile.pixels+=static_cast<uint64_t>(visible.right-visible.left)*(visible.bottom-visible.top);
        if(remapRow>=0)++g_cpuSpriteProfile.remapped;else ++g_cpuSpriteProfile.keyed;return true;
    }
    void EnableRetailSolidPolygons()
    {
        g_stockPolygonKernel=NativeSolidPolygon::RetailKernelMatches()?
            reinterpret_cast<NativeSolidPolygon::Kernel>(0x4C0330):nullptr;
        Log("SOLID-POLYGON deferred=%u retailKernel=validated-non-null-target",g_stockPolygonKernel!=nullptr);
    }
    bool CaptureStockPolygon(const DWORD* args)
    {
#if HARDWARE_RENDERER_ENABLE
        if(InterlockedCompareExchange(&g_nativeVulkanActive,0,0)!=0)
        {
            if(!HasCandidate() || g_currentCandidate || OwnDirectPiece() ||
                g_tracking.copied || g_retainFrame || !g_allUnits || !g_sceneHardware || !g_backendGood || g_forceCPU ||
                g_layers.empty() || !HasLayerRoom())return false;
            const auto* target=reinterpret_cast<const NativeStockDraws::Target*>(args[1]);
            const auto* points=reinterpret_cast<const LONG*>(args[2]);
            const unsigned count=args[3];
            if(!target || !points || count<3 || count>32 || target->pixels!=g_tracking.pixels ||
                target->pitch!=g_tracking.pitch || target->width<1 || target->height<1 ||
                static_cast<unsigned>(target->width)>g_tracking.canvasWidth ||
                static_cast<unsigned>(target->height)>g_tracking.canvasHeight ||
                target->clip.left<0 || target->clip.top<0 || target->clip.right>=target->width ||
                target->clip.bottom>=target->height)return false;
            const RECT clip={target->clip.left,target->clip.top,target->clip.right+1,target->clip.bottom+1};
            NativeStockDraws::PolygonFootprint footprint;
            const int status=NativeStockDraws::PolygonBounds(points,count,clip,footprint);
            if(status==0)return true; // Completely clipped out: skip CPU raster.
            if(status<0 || footprint.wide || footprint.arithmeticRisk)return false;
            const RECT bounds=footprint.rect;
            const unsigned width=bounds.right-bounds.left,height=bounds.bottom-bounds.top;
            if(!width || !height || width>8192 || height>8192)return false;
            const unsigned triCount=count-2;
            unsigned frontTris=0;
            bool hasNegative=false;
            for(unsigned t=0;t<triCount;++t)
            {
                const int64_t cross=
                    int64_t(points[(t+1)*2]-points[0])*(points[(t+2)*2+1]-points[1])-
                    int64_t(points[(t+1)*2+1]-points[1])*(points[(t+2)*2]-points[0]);
                if(cross>0)++frontTris;
                else if(cross<0)hasNegative=true;
            }
            if(!frontTris)return true; // Back-facing or degenerate polygon: stock 0x4C0330 draws nothing.
            if(hasNegative)return false; // Mixed winding / concave: defer to stock 0x4C0330.
            if(EmptyOwnership(bounds))return false;
            if(g_layers.size()+frontTris>=MaxWorldLayers ||
                g_layerBytes+NativeMaskCharge(width,height)*frontTris>64*1024*1024)return false;
            const auto* base=CurrentPaletteUnit();
            if(!base)return false;
            const auto unit=SpriteStyle(*base,width,height,0,false,false,{});
            const int color=static_cast<int>(args[4]&255u);
            const RECT localRect={0,0,static_cast<LONG>(width),static_cast<LONG>(height)};
            const LONG left=bounds.left/LayerCellSize(),right=(bounds.right-1)/LayerCellSize();
            const LONG top=bounds.top/LayerCellSize(),bottom=(bounds.bottom-1)/LayerCellSize();
            FlushStockNanoIfOverlaps(bounds);
            const size_t startLayers=g_layers.size();
            try
            {
                for(unsigned t=0;t<triCount;++t)
                {
                    const int64_t cross=
                        int64_t(points[(t+1)*2]-points[0])*(points[(t+2)*2+1]-points[1])-
                        int64_t(points[(t+1)*2+1]-points[1])*(points[(t+2)*2]-points[0]);
                    if(cross<=0)continue;
                    const unsigned index=static_cast<unsigned>(g_layers.size());
                    Layer layer;
                    layer.unit=unit;layer.rect=bounds;
                    layer.mask.SetRect(width,height,localRect);
                    layer.counted=false;layer.cpuSkipped=true;
                    layer.gpuPolyColor=color;
                    layer.gpuQuadXY[0]=static_cast<float>(points[0]);
                    layer.gpuQuadXY[1]=static_cast<float>(points[1]);
                    layer.gpuQuadXY[2]=static_cast<float>(points[(t+1)*2]);
                    layer.gpuQuadXY[3]=static_cast<float>(points[(t+1)*2+1]);
                    layer.gpuQuadXY[4]=static_cast<float>(points[(t+2)*2]);
                    layer.gpuQuadXY[5]=static_cast<float>(points[(t+2)*2+1]);
                    g_layers.push_back(std::move(layer));
                    g_layerVisits.push_back(0);
                    for(LONG y=top;y<=bottom;++y)for(LONG x=left;x<=right;++x)
                        g_layerGrid[y*g_gridColumns+x].push_back(index);
                    IncludeLatestOwnership();
                    g_layerBytes+=NativeMaskCharge(width,height);
                }
            }
            catch(...)
            {
                while(g_layers.size()>startLayers)
                {
                    const unsigned idx=static_cast<unsigned>(g_layers.size()-1);
                    for(LONG y=top;y<=bottom;++y)for(LONG x=left;x<=right;++x)
                    {
                        auto& cell=g_layerGrid[y*g_gridColumns+x];
                        if(!cell.empty() && cell.back()==idx)cell.pop_back();
                    }
                    if(g_layerVisits.size()>idx)g_layerVisits.pop_back();
                    g_layers.pop_back();
                }
                return false;
            }
            ++g_queuedPolygons;
            g_tracking.placement.valid=true;
            UnionRect(&g_tracking.placement.rect,&g_tracking.placement.rect,&bounds);
            MarkOmittedBase();
            return true;
        }
#endif
        if(!g_stockPolygonKernel || !HasCandidate() || g_currentCandidate || OwnDirectPiece() ||
            g_tracking.copied || g_retainFrame || !g_allUnits || !g_sceneHardware || !g_backendGood || g_forceCPU ||
            g_layers.empty() || !HasLayerRoom() || g_queuedPolygons>=2048)return false;
        const auto* target=reinterpret_cast<const NativeStockDraws::Target*>(args[1]);
        const auto* points=reinterpret_cast<const LONG*>(args[2]);
        const unsigned count=args[3];
        if(!target || !points || count<3 || count>4 || target->pixels!=g_tracking.pixels ||
            target->pitch!=g_tracking.pitch || target->width<1 || target->height<1 ||
            static_cast<unsigned>(target->width)>g_tracking.canvasWidth ||
            static_cast<unsigned>(target->height)>g_tracking.canvasHeight ||
            target->clip.left<0 || target->clip.top<0 || target->clip.right>=target->width ||
            target->clip.bottom>=target->height)return false;

        const RECT clip={target->clip.left,target->clip.top,target->clip.right+1,target->clip.bottom+1};
        NativeStockDraws::PolygonFootprint footprint;
        if(NativeStockDraws::PolygonBounds(points,count,clip,footprint)!=1 || footprint.wide || footprint.arithmeticRisk)return false;
        // Restrict worker replay to strictly convex rings. Degenerate and
        // self-intersecting shapes retain the original engine draw.
        for(unsigned i=0;i<count;++i)
        {
            const LONG* a=points+i*2;
            const LONG* b=points+((i+1)%count)*2;
            const LONG* c=points+((i+2)%count)*2;
            const int64_t cross=int64_t(b[0]-a[0])*(c[1]-b[1])-int64_t(b[1]-a[1])*(c[0]-b[0]);
            if(cross<=0)return false;
        }
        const RECT bounds=footprint.rect;
        const unsigned width=bounds.right-bounds.left,height=bounds.bottom-bounds.top;
        const size_t bytes=static_cast<size_t>(width)*height;
        if(width>128 || height>128 || bytes>2*1024*1024-g_queuedPolygonBytes ||
            g_layerBytes+NativeMaskCharge(width,height)>64*1024*1024)return false;
        // If no model or queued effect owns these pixels, TA can paint them
        // directly in the base. Keeping them there avoids unnecessary uploads.
        if(EmptyOwnership(bounds))return false;
        const auto* base=CurrentPaletteUnit();
        if(!base)return false;

        auto sprite=std::make_shared<Sprite>();
        sprite->width=width;sprite->height=height;sprite->key=static_cast<BYTE>(args[4]^0xff);
        sprite->visible={0,0,static_cast<LONG>(width),static_cast<LONG>(height)};
        sprite->pixels.resize(bytes);
        sprite->polygon=std::make_unique<NativeSolidPolygon::Command>();
        auto& command=*sprite->polygon;
        command.kernel=g_stockPolygonKernel;command.count=count;command.color=static_cast<BYTE>(args[4]);
        for(unsigned i=0;i<count;++i)
        {
            command.points[i*2]=points[i*2]-bounds.left;
            command.points[i*2+1]=points[i*2+1]-bounds.top;
        }
        const auto index=static_cast<unsigned>(g_layers.size());
        Layer layer;
        layer.unit=SpriteStyle(*base,width,height,sprite->key,false,false,{});
        layer.sprite=std::move(sprite);layer.rect=bounds;
        layer.mask.SetRect(width,height,layer.sprite->visible);
        layer.counted=false;layer.cpuSkipped=true;
        const LONG left=bounds.left/LayerCellSize(),right=(bounds.right-1)/LayerCellSize();
        const LONG top=bounds.top/LayerCellSize(),bottom=(bounds.bottom-1)/LayerCellSize();
        FlushStockNanoIfOverlaps(bounds);
        g_layers.push_back(std::move(layer));
        try
        {
            g_layerVisits.push_back(0);
            for(LONG y=top;y<=bottom;++y)for(LONG x=left;x<=right;++x)
                g_layerGrid[y*g_gridColumns+x].push_back(index);
        }
        catch(...)
        {
            for(LONG y=top;y<=bottom;++y)for(LONG x=left;x<=right;++x)
            {
                auto& cell=g_layerGrid[y*g_gridColumns+x];
                if(!cell.empty() && cell.back()==index)cell.pop_back();
            }
            if(g_layerVisits.size()>index)g_layerVisits.pop_back();
            g_layers.pop_back();
            return false;
        }
        IncludeLatestOwnership();
        g_layerBytes+=NativeMaskCharge(width,height);
        ++g_queuedPolygons;g_queuedPolygonBytes+=bytes;
        g_tracking.placement.valid=true;
        UnionRect(&g_tracking.placement.rect,&g_tracking.placement.rect,&bounds);
        MarkOmittedBase();
        return true;
    }
    bool ReadPolygonHeader(const DWORD* args,NativeStockDraws::Target& target,const LONG*& points,unsigned& count)
    {
        __try
        {
            const auto* targetPtr=reinterpret_cast<const NativeStockDraws::Target*>(args[1]);
            if(!targetPtr)return false;
            target=*targetPtr;
            points=reinterpret_cast<const LONG*>(args[2]);
            count=args[3];
            return true;
        }
        __except(EXCEPTION_EXECUTE_HANDLER){return false;}
    }
    int SafePolygonBounds(const LONG* points,unsigned count,const RECT& clip,NativeStockDraws::PolygonFootprint& footprint)
    {
        __try
        {
            return NativeStockDraws::PolygonBounds(points,count,clip,footprint);
        }
        __except(EXCEPTION_EXECUTE_HANDLER){return -1;}
    }
    int CaptureOrSkipStockPolygon(const DWORD* args)
    {
        if(!HasCandidate() || g_currentCandidate || OwnDirectPiece() || g_tracking.copied)return 0;
        NativeStockDraws::Target target={};
        const LONG* points=nullptr;
        unsigned count=0;
        if(!ReadPolygonHeader(args,target,points,count))return -1;
        if(target.pixels!=g_tracking.pixels || target.pitch!=g_tracking.pitch)return 0;
        if(g_retainFrame)return 1;
        if(CaptureStockPolygon(args))return 1;
        if(!points || count<3 || count>4096 ||
            target.width<1 || target.height<1 ||
            static_cast<unsigned>(target.width)>g_tracking.canvasWidth ||
            static_cast<unsigned>(target.height)>g_tracking.canvasHeight ||
            target.clip.left<0 || target.clip.top<0 ||
            target.clip.right>=target.width || target.clip.bottom>=target.height)return -1;
        const RECT clip={target.clip.left,target.clip.top,target.clip.right+1,target.clip.bottom+1};
        NativeStockDraws::PolygonFootprint footprint;
        const int status=SafePolygonBounds(points,count,clip,footprint);
        if(status==0)return 1;
        if(status>0 && !footprint.arithmeticRisk && EmptyOwnership(footprint.rect))return 0;
        return -1;
    }
    bool ReadTexturedQuadArgs(const DWORD* args,NativeStockDraws::Target& target,NativeStockDraws::Gaf& gaf,LONG dst[8],LONG src[8])
    {
        __try
        {
            const auto* targetPtr=reinterpret_cast<const NativeStockDraws::Target*>(args[1]);
            const auto* gafPtr=reinterpret_cast<const NativeStockDraws::Gaf*>(args[2]);
            const auto* dstPtr=reinterpret_cast<const LONG*>(args[3]);
            const auto* srcPtr=reinterpret_cast<const LONG*>(args[4]);
            if(!targetPtr || !gafPtr || !dstPtr)return false;
            target=*targetPtr;
            gaf=*gafPtr;
            if(!gaf.width || !gaf.height || gaf.width>2048 || gaf.height>2048 || !gaf.color || gaf.compressed)return false;
            memcpy(dst,dstPtr,sizeof(LONG)*8);
            if(srcPtr)memcpy(src,srcPtr,sizeof(LONG)*8);
            else
            {
                src[0]=0;src[1]=0;
                src[2]=static_cast<LONG>(gaf.width)-1;src[3]=0;
                src[4]=static_cast<LONG>(gaf.width)-1;src[5]=static_cast<LONG>(gaf.height)-1;
                src[6]=0;src[7]=static_cast<LONG>(gaf.height)-1;
            }
            return true;
        }
        __except(EXCEPTION_EXECUTE_HANDLER){return false;}
    }
    bool CaptureStockTexturedQuad(const DWORD* args)
    {
#if HARDWARE_RENDERER_ENABLE
        if(!InterlockedCompareExchange(&g_nativeVulkanActive,0,0) || !HasCandidate() || g_currentCandidate ||
            OwnDirectPiece() || g_tracking.copied || g_retainFrame || !g_allUnits || !g_sceneHardware ||
            !g_backendGood || g_forceCPU || g_layers.empty() || !HasLayerRoom())return false;
        NativeStockDraws::Target target={};
        NativeStockDraws::Gaf gaf={};
        LONG dst[8]={};
        LONG src[8]={};
        if(!ReadTexturedQuadArgs(args,target,gaf,dst,src))return false;
        if(target.pixels!=g_tracking.pixels || target.pitch!=g_tracking.pitch || target.width<1 || target.height<1 ||
            static_cast<unsigned>(target.width)>g_tracking.canvasWidth ||
            static_cast<unsigned>(target.height)>g_tracking.canvasHeight ||
            target.clip.left<0 || target.clip.top<0 || target.clip.right>=target.width ||
            target.clip.bottom>=target.height)return false;
        for(int k=0;k<8;++k)if(src[k]<-32768 || src[k]>32767)return false;
        const RECT clip={target.clip.left,target.clip.top,target.clip.right+1,target.clip.bottom+1};
        NativeStockDraws::PolygonFootprint footprint;
        const int status=NativeStockDraws::PolygonBounds(dst,4,clip,footprint);
        if(status==0)return true; // Completely clipped out: skip CPU raster.
        if(status<0 || footprint.wide || footprint.arithmeticRisk)return false;
        const RECT bounds=footprint.rect;
        const unsigned width=bounds.right-bounds.left,height=bounds.bottom-bounds.top;
        if(!width || !height || width>8192 || height>8192)return false;
        const int64_t cross0=int64_t(dst[2]-dst[0])*(dst[5]-dst[1])-int64_t(dst[3]-dst[1])*(dst[4]-dst[0]);
        const int64_t cross1=int64_t(dst[4]-dst[0])*(dst[7]-dst[1])-int64_t(dst[5]-dst[1])*(dst[6]-dst[0]);
        if(cross0<=0 && cross1<=0)return true; // Back-facing or degenerate quad: stock 0x4C7580 draws nothing.
        if(cross0<0 || cross1<0)return false;  // Mixed winding: defer to stock raster.
        if(EmptyOwnership(bounds))return false;
        if(g_layerBytes+NativeMaskCharge(width,height)>64*1024*1024)return false;
        const auto* base=CurrentPaletteUnit();
        if(!base)return false;
        auto sprite=OwnSprite(gaf.width,gaf.height,0,gaf.color,false);
        if(!sprite)return false;
        const auto index=static_cast<unsigned>(g_layers.size());
        Layer layer;
        layer.unit=SpriteStyle(*base,width,height,0,false,false,{});
        layer.sprite=std::move(sprite);
        layer.rect=bounds;
        layer.mask.SetRect(width,height,{0,0,static_cast<LONG>(width),static_cast<LONG>(height)});
        layer.counted=false;layer.cpuSkipped=true;
        layer.gpuTexturedQuad=true;
        for(int k=0;k<8;++k)
        {
            layer.gpuQuadXY[k]=static_cast<float>(dst[k]);
            layer.gpuQuadUV[k]=static_cast<int16_t>(src[k]);
        }
        const LONG left=bounds.left/LayerCellSize(),right=(bounds.right-1)/LayerCellSize();
        const LONG top=bounds.top/LayerCellSize(),bottom=(bounds.bottom-1)/LayerCellSize();
        FlushStockNanoIfOverlaps(bounds);
        g_layers.push_back(std::move(layer));
        try
        {
            g_layerVisits.push_back(0);
            for(LONG y=top;y<=bottom;++y)for(LONG x=left;x<=right;++x)
                g_layerGrid[y*g_gridColumns+x].push_back(index);
        }
        catch(...)
        {
            for(LONG y=top;y<=bottom;++y)for(LONG x=left;x<=right;++x)
            {
                auto& cell=g_layerGrid[y*g_gridColumns+x];
                if(!cell.empty() && cell.back()==index)cell.pop_back();
            }
            if(g_layerVisits.size()>index)g_layerVisits.pop_back();
            g_layers.pop_back();
            return false;
        }
        IncludeLatestOwnership();
        g_layerBytes+=NativeMaskCharge(width,height);
        g_tracking.placement.valid=true;
        UnionRect(&g_tracking.placement.rect,&g_tracking.placement.rect,&bounds);
        MarkOmittedBase();
        return true;
#else
        (void)args;
        return false;
#endif
    }
    int CaptureOrSkipStockTexturedQuad(const DWORD* args)
    {
        if(!HasCandidate() || g_currentCandidate || OwnDirectPiece() || g_tracking.copied)return 0;
        NativeStockDraws::Target target={};
        NativeStockDraws::Gaf gaf={};
        LONG dst[8]={};
        LONG src[8]={};
        if(!ReadTexturedQuadArgs(args,target,gaf,dst,src))return -1;
        if(target.pixels!=g_tracking.pixels || target.pitch!=g_tracking.pitch)return 0;
        if(g_retainFrame)return 1;
        if(CaptureStockTexturedQuad(args))return 1;
        if(target.width<1 || target.height<1 ||
            static_cast<unsigned>(target.width)>g_tracking.canvasWidth ||
            static_cast<unsigned>(target.height)>g_tracking.canvasHeight ||
            target.clip.left<0 || target.clip.top<0 ||
            target.clip.right>=target.width || target.clip.bottom>=target.height)return -1;
        const RECT clip={target.clip.left,target.clip.top,target.clip.right+1,target.clip.bottom+1};
        NativeStockDraws::PolygonFootprint footprint;
        const int status=NativeStockDraws::PolygonBounds(dst,4,clip,footprint);
        if(status==0)return 1;
        if(status>0 && !footprint.arithmeticRisk && EmptyOwnership(footprint.rect))return 0;
        return -1;
    }
#if HARDWARE_RENDERER_ENABLE
    bool ReadGrayTableBytes(const BYTE* display,BYTE out[256])
    {
        __try
        {
            if(!display)return false;
#ifndef TADR_MODEL_TEST
            const BYTE* table=reinterpret_cast<const TAProgramStruct*>(display)->GRAY_TABLE;
#else
            const BYTE* table=*reinterpret_cast<const BYTE* const*>(display+0xCC);
#endif
            if(!table)return false;
            memcpy(out,table,256);
            return true;
        }
        __except(EXCEPTION_EXECUTE_HANDLER){return false;}
    }
    std::shared_ptr<const std::array<BYTE,256>> SnapshotGrayTable(const BYTE* display)
    {
        if(g_frameGrayTable)return g_frameGrayTable;
        BYTE raw[256]={};
        if(!ReadGrayTableBytes(display,raw))return nullptr;
        auto copy=std::make_shared<std::array<BYTE,256>>();
        memcpy(copy->data(),raw,256);
        g_frameGrayTable=copy;
        return g_frameGrayTable;
    }
    bool ReadGrayRectArgs(const DWORD* args,WORD& flags,const BYTE*& display,NativeStockDraws::Target& target,RECT& rect)
    {
        __try
        {
#ifndef TADR_MODEL_TEST
            const TAProgramStruct* program=*TAProgramStruct_PtrPtr;
            display=reinterpret_cast<const BYTE*>(program);
            if(!program)return false;
            flags=static_cast<WORD>(static_cast<BYTE>(program->IsFullScreen_mask)) |
                (static_cast<WORD>(static_cast<BYTE>(program->field_F1))<<8);
#else
            display=*reinterpret_cast<const BYTE* const*>(0x51FBD0);
            if(!display)return false;
            flags=*reinterpret_cast<const WORD*>(display+0xF0);
#endif
            if(!(flags&0x100u))return true;
            const auto* t=reinterpret_cast<const NativeStockDraws::Target*>(args[1]);
            const auto* r=reinterpret_cast<const RECT*>(args[2]);
            if(!t || !r)return false;
            target=*t;rect=*r;
            return true;
        }
        __except(EXCEPTION_EXECUTE_HANDLER){return false;}
    }
    bool ReadGraySpriteArgs(const DWORD* args,WORD& flags,const BYTE*& display,NativeStockDraws::Target& target,NativeStockDraws::Gaf& gaf,int& x,int& y)
    {
        __try
        {
#ifndef TADR_MODEL_TEST
            const TAProgramStruct* program=*TAProgramStruct_PtrPtr;
            display=reinterpret_cast<const BYTE*>(program);
            if(!program)return false;
            flags=static_cast<WORD>(static_cast<BYTE>(program->IsFullScreen_mask)) |
                (static_cast<WORD>(static_cast<BYTE>(program->field_F1))<<8);
#else
            display=*reinterpret_cast<const BYTE* const*>(0x51FBD0);
            if(!display)return false;
            flags=*reinterpret_cast<const WORD*>(display+0xF0);
#endif
            if(!(flags&0x100u))return true;
            const auto* t=reinterpret_cast<const NativeStockDraws::Target*>(args[1]);
            const auto* g=reinterpret_cast<const NativeStockDraws::Gaf*>(args[2]);
            if(!t || !g)return false;
            target=*t;gaf=*g;
            x=static_cast<int>(args[3]);y=static_cast<int>(args[4]);
            return true;
        }
        __except(EXCEPTION_EXECUTE_HANDLER){return false;}
    }
    bool ReadDitherRectArgs(const DWORD* args,NativeStockDraws::Target& target,RECT& rect,int& phase)
    {
        __try
        {
            const auto* t=reinterpret_cast<const NativeStockDraws::Target*>(args[1]);
            const auto* r=reinterpret_cast<const RECT*>(args[2]);
            if(!t || !r)return false;
            target=*t;rect=*r;
            phase=static_cast<int>(args[3]);
            return true;
        }
        __except(EXCEPTION_EXECUTE_HANDLER){return false;}
    }
    bool ReadDitherSpriteArgs(const DWORD* args,NativeStockDraws::Target& target,NativeStockDraws::Gaf& gaf,int& x,int& y,int& parity)
    {
        __try
        {
            const auto* t=reinterpret_cast<const NativeStockDraws::Target*>(args[1]);
            const auto* g=reinterpret_cast<const NativeStockDraws::Gaf*>(args[2]);
            if(!t || !g)return false;
            target=*t;gaf=*g;
            x=static_cast<int>(args[3]);y=static_cast<int>(args[4]);
            parity=static_cast<int>(args[5]);
            return true;
        }
        __except(EXCEPTION_EXECUTE_HANDLER){return false;}
    }
#endif
    bool CaptureDitherRect(const DWORD* args)
    {
#if HARDWARE_RENDERER_ENABLE
        if(!InterlockedCompareExchange(&g_nativeVulkanActive,0,0))return false;
        if(!HasCandidate() || OwnDirectPiece())return true;
        if(g_currentCandidate || g_tracking.copied || g_retainFrame || !g_allUnits || !g_sceneHardware ||
            !g_backendGood || g_forceCPU || g_layers.empty() || !HasLayerRoom())return false;
        NativeStockDraws::Target target={};RECT rect={};int phase=0;
        if(!ReadDitherRectArgs(args,target,rect,phase))return false;
        if(!TracksPixels(target.pixels,target.pitch))return true;
        if(target.width<1 || target.height<1 || target.width>8192 || target.height>8192 || target.pitch<target.width ||
            target.clip.left<-32768 || target.clip.top<-32768 || target.clip.right>32767 || target.clip.bottom>32767 ||
            rect.left<-16384 || rect.top<-16384 || rect.right>16384 || rect.bottom>16384)return false;
        const uintptr_t offset=reinterpret_cast<uintptr_t>(target.pixels)-reinterpret_cast<uintptr_t>(g_tracking.pixels);
        const LONG ox=static_cast<LONG>(offset%target.pitch),oy=static_cast<LONG>(offset/target.pitch);
        RECT input={rect.left+ox,rect.top+oy,rect.right+1+ox,rect.bottom+1+oy};
        RECT clip={target.clip.left+ox,target.clip.top+oy,target.clip.right+1+ox,target.clip.bottom+1+oy};
        RECT canvas={0,0,static_cast<LONG>(g_tracking.canvasWidth),static_cast<LONG>(g_tracking.canvasHeight)};
        RECT visible={};
        if(!IntersectRect(&visible,&input,&clip) || !IntersectRect(&visible,&visible,&canvas))return true;
        if(EmptyOwnership(visible))return true;
        const unsigned width=static_cast<unsigned>(visible.right-visible.left);
        const unsigned height=static_cast<unsigned>(visible.bottom-visible.top);
        if(!width || !height || width>8192 || height>8192 || g_layerBytes+NativeMaskCharge(width,height)>64*1024*1024)return false;
        const auto* base=CurrentPaletteUnit();
        if(!base)return false;
        FlushStockNanoIfOverlaps(visible);
        const auto index=static_cast<unsigned>(g_layers.size());
        Layer layer;
        layer.unit=SpriteStyle(*base,width,height,0,false,false,{});
        layer.rect=visible;
        layer.mask.SetRect(width,height,{0,0,static_cast<LONG>(width),static_cast<LONG>(height)});
        layer.counted=false;layer.cpuSkipped=true;layer.gpuGrayRect=true;
        layer.fogDither=static_cast<BYTE>(1+((phase+ox+oy)&1));
        const LONG left=visible.left/LayerCellSize(),right=(visible.right-1)/LayerCellSize();
        const LONG top=visible.top/LayerCellSize(),bottom=(visible.bottom-1)/LayerCellSize();
        g_layers.push_back(std::move(layer));
        try
        {
            g_layerVisits.push_back(0);
            for(LONG y=top;y<=bottom;++y)for(LONG x=left;x<=right;++x)
                g_layerGrid[y*g_gridColumns+x].push_back(index);
        }
        catch(...)
        {
            for(LONG y=top;y<=bottom;++y)for(LONG x=left;x<=right;++x)
            {
                auto& cell=g_layerGrid[y*g_gridColumns+x];
                if(!cell.empty() && cell.back()==index)cell.pop_back();
            }
            if(g_layerVisits.size()>index)g_layerVisits.pop_back();
            g_layers.pop_back();
            return false;
        }
        IncludeLatestOwnership();
        g_layerBytes+=NativeMaskCharge(width,height);
        g_tracking.placement.valid=true;
        UnionRect(&g_tracking.placement.rect,&g_tracking.placement.rect,&visible);
        return true;
#else
        (void)args;
        return false;
#endif
    }
    bool CaptureDitherSprite(const DWORD* args)
    {
#if HARDWARE_RENDERER_ENABLE
        if(!InterlockedCompareExchange(&g_nativeVulkanActive,0,0))return false;
        if(!HasCandidate() || OwnDirectPiece())return true;
        if(g_currentCandidate || g_tracking.copied || g_retainFrame || !g_allUnits || !g_sceneHardware ||
            !g_backendGood || g_forceCPU || g_layers.empty() || !HasLayerRoom())return false;
        NativeStockDraws::Target target={};NativeStockDraws::Gaf gaf={};int x=0,y=0,parity=0;
        if(!ReadDitherSpriteArgs(args,target,gaf,x,y,parity))return false;
        if(gaf.compressed || (gaf.subimages&255))return true;
        if(!TracksPixels(target.pixels,target.pitch))return true;
        if(!gaf.width || !gaf.height || gaf.width>2048 || gaf.height>2048 || !gaf.color ||
            x<-16384 || x>16384 || y<-16384 || y>16384 ||
            target.clip.left<-32768 || target.clip.top<-32768 || target.clip.right>32767 || target.clip.bottom>32767)return false;
        const uintptr_t offset=reinterpret_cast<uintptr_t>(target.pixels)-reinterpret_cast<uintptr_t>(g_tracking.pixels);
        const LONG ox=static_cast<LONG>(offset%target.pitch),oy=static_cast<LONG>(offset/target.pitch);
        const LONG sx=static_cast<LONG>(x-gaf.hotX)+ox,sy=static_cast<LONG>(y-gaf.hotY)+oy;
        RECT input={sx,sy,sx+static_cast<LONG>(gaf.width),sy+static_cast<LONG>(gaf.height)};
        RECT clip={target.clip.left+ox,target.clip.top+oy,target.clip.right+1+ox,target.clip.bottom+1+oy};
        RECT canvas={0,0,static_cast<LONG>(g_tracking.canvasWidth),static_cast<LONG>(g_tracking.canvasHeight)};
        RECT visible={};
        if(!IntersectRect(&visible,&input,&clip) || !IntersectRect(&visible,&visible,&canvas))return true;
        if(EmptyOwnership(visible))return true;
        if(g_layerBytes+NativeMaskCharge(gaf.width,gaf.height)>64*1024*1024)return false;
        const auto* base=CurrentPaletteUnit();
        if(!base)return false;
        auto sprite=OwnSprite(gaf.width,gaf.height,gaf.key,gaf.color,false);
        if(!sprite)return false;
        FlushStockNanoIfOverlaps(visible);
        const auto index=static_cast<unsigned>(g_layers.size());
        Layer layer;
        layer.unit=SpriteStyle(*base,gaf.width,gaf.height,gaf.key,false,false,{});
        layer.sprite=std::move(sprite);
        layer.rect=input;
        RECT local=visible;OffsetRect(&local,-input.left,-input.top);
        layer.mask.SetRect(gaf.width,gaf.height,local);
        layer.counted=false;layer.cpuSkipped=true;layer.gpuGraySprite=true;
        layer.fogDither=static_cast<BYTE>(1+((parity+ox+oy)&1));
        const LONG left=visible.left/LayerCellSize(),right=(visible.right-1)/LayerCellSize();
        const LONG top=visible.top/LayerCellSize(),bottom=(visible.bottom-1)/LayerCellSize();
        g_layers.push_back(std::move(layer));
        try
        {
            g_layerVisits.push_back(0);
            for(LONG gy=top;gy<=bottom;++gy)for(LONG gx=left;gx<=right;++gx)
                g_layerGrid[gy*g_gridColumns+gx].push_back(index);
        }
        catch(...)
        {
            for(LONG gy=top;gy<=bottom;++gy)for(LONG gx=left;gx<=right;++gx)
            {
                auto& cell=g_layerGrid[gy*g_gridColumns+gx];
                if(!cell.empty() && cell.back()==index)cell.pop_back();
            }
            if(g_layerVisits.size()>index)g_layerVisits.pop_back();
            g_layers.pop_back();
            return false;
        }
        IncludeLatestOwnership();
        g_layerBytes+=NativeMaskCharge(gaf.width,gaf.height);
        g_tracking.placement.valid=true;
        UnionRect(&g_tracking.placement.rect,&g_tracking.placement.rect,&visible);
        return true;
#else
        (void)args;
        return false;
#endif
    }
    bool CaptureGrayRect(const DWORD* args)
    {
#if HARDWARE_RENDERER_ENABLE
        if(!InterlockedCompareExchange(&g_nativeVulkanActive,0,0))return false;
        if(!HasCandidate() || OwnDirectPiece())return true;
        if(g_currentCandidate || g_tracking.copied || g_retainFrame || !g_allUnits || !g_sceneHardware ||
            !g_backendGood || g_forceCPU || g_layers.empty() || !HasLayerRoom())return false;
        WORD flags=0;const BYTE* display=nullptr;NativeStockDraws::Target target={};RECT rect={};
        if(!ReadGrayRectArgs(args,flags,display,target,rect))return false;
        if(!(flags&0x100u))return true;
        if(!TracksPixels(target.pixels,target.pitch))return true;
        if(target.width<1 || target.height<1 || target.width>8192 || target.height>8192 || target.pitch<target.width ||
            target.clip.left<-32768 || target.clip.top<-32768 || target.clip.right>32767 || target.clip.bottom>32767 ||
            rect.left<-16384 || rect.top<-16384 || rect.right>16384 || rect.bottom>16384)return false;
        const uintptr_t offset=reinterpret_cast<uintptr_t>(target.pixels)-reinterpret_cast<uintptr_t>(g_tracking.pixels);
        const LONG ox=static_cast<LONG>(offset%target.pitch),oy=static_cast<LONG>(offset/target.pitch);
        RECT input={rect.left+ox,rect.top+oy,rect.right+1+ox,rect.bottom+1+oy};
        RECT clip={target.clip.left+ox,target.clip.top+oy,target.clip.right+1+ox,target.clip.bottom+1+oy};
        RECT canvas={0,0,static_cast<LONG>(g_tracking.canvasWidth),static_cast<LONG>(g_tracking.canvasHeight)};
        RECT visible={};
        if(!IntersectRect(&visible,&input,&clip) || !IntersectRect(&visible,&visible,&canvas))return true;
        if(EmptyOwnership(visible))return true;
        const unsigned width=static_cast<unsigned>(visible.right-visible.left);
        const unsigned height=static_cast<unsigned>(visible.bottom-visible.top);
        if(!width || !height || width>8192 || height>8192 || g_layerBytes+NativeMaskCharge(width,height)>64*1024*1024)return false;
        const auto* base=CurrentPaletteUnit();
        if(!base)return false;
        auto grayTable=SnapshotGrayTable(display);
        if(!grayTable)return false;
        FlushStockNanoIfOverlaps(visible);
        const auto index=static_cast<unsigned>(g_layers.size());
        Layer layer;
        layer.unit=SpriteStyle(*base,width,height,0,false,false,{});
        layer.rect=visible;
        layer.mask.SetRect(width,height,{0,0,static_cast<LONG>(width),static_cast<LONG>(height)});
        layer.counted=false;layer.cpuSkipped=true;layer.gpuGrayRect=true;
        layer.grayTable=std::move(grayTable);
        const LONG left=visible.left/LayerCellSize(),right=(visible.right-1)/LayerCellSize();
        const LONG top=visible.top/LayerCellSize(),bottom=(visible.bottom-1)/LayerCellSize();
        g_layers.push_back(std::move(layer));
        try
        {
            g_layerVisits.push_back(0);
            for(LONG y=top;y<=bottom;++y)for(LONG x=left;x<=right;++x)
                g_layerGrid[y*g_gridColumns+x].push_back(index);
        }
        catch(...)
        {
            for(LONG y=top;y<=bottom;++y)for(LONG x=left;x<=right;++x)
            {
                auto& cell=g_layerGrid[y*g_gridColumns+x];
                if(!cell.empty() && cell.back()==index)cell.pop_back();
            }
            if(g_layerVisits.size()>index)g_layerVisits.pop_back();
            g_layers.pop_back();
            return false;
        }
        IncludeLatestOwnership();
        g_layerBytes+=NativeMaskCharge(width,height);
        g_tracking.placement.valid=true;
        UnionRect(&g_tracking.placement.rect,&g_tracking.placement.rect,&visible);
        return true;
#else
        (void)args;
        return false;
#endif
    }
    bool CaptureGraySprite(const DWORD* args)
    {
#if HARDWARE_RENDERER_ENABLE
        if(!InterlockedCompareExchange(&g_nativeVulkanActive,0,0))return false;
        if(!HasCandidate() || OwnDirectPiece())return true;
        if(g_currentCandidate || g_tracking.copied || g_retainFrame || !g_allUnits || !g_sceneHardware ||
            !g_backendGood || g_forceCPU || g_layers.empty() || !HasLayerRoom())return false;
        WORD flags=0;const BYTE* display=nullptr;NativeStockDraws::Target target={};NativeStockDraws::Gaf gaf={};int x=0,y=0;
        if(!ReadGraySpriteArgs(args,flags,display,target,gaf,x,y))return false;
        if(!(flags&0x100u) || gaf.compressed || (gaf.subimages&255))return true;
        if(!TracksPixels(target.pixels,target.pitch))return true;
        if(!gaf.width || !gaf.height || gaf.width>2048 || gaf.height>2048 || !gaf.color ||
            x<-16384 || x>16384 || y<-16384 || y>16384 ||
            target.clip.left<-32768 || target.clip.top<-32768 || target.clip.right>32767 || target.clip.bottom>32767)return false;
        const uintptr_t offset=reinterpret_cast<uintptr_t>(target.pixels)-reinterpret_cast<uintptr_t>(g_tracking.pixels);
        const LONG ox=static_cast<LONG>(offset%target.pitch),oy=static_cast<LONG>(offset/target.pitch);
        const LONG sx=static_cast<LONG>(x-gaf.hotX)+ox,sy=static_cast<LONG>(y-gaf.hotY)+oy;
        RECT input={sx,sy,sx+static_cast<LONG>(gaf.width),sy+static_cast<LONG>(gaf.height)};
        RECT clip={target.clip.left+ox,target.clip.top+oy,target.clip.right+1+ox,target.clip.bottom+1+oy};
        RECT canvas={0,0,static_cast<LONG>(g_tracking.canvasWidth),static_cast<LONG>(g_tracking.canvasHeight)};
        RECT visible={};
        if(!IntersectRect(&visible,&input,&clip) || !IntersectRect(&visible,&visible,&canvas))return true;
        if(EmptyOwnership(visible))return true;
        if(g_layerBytes+NativeMaskCharge(gaf.width,gaf.height)>64*1024*1024)return false;
        const auto* base=CurrentPaletteUnit();
        if(!base)return false;
        auto sprite=OwnSprite(gaf.width,gaf.height,gaf.key,gaf.color,false);
        if(!sprite)return false;
        auto grayTable=SnapshotGrayTable(display);
        if(!grayTable)return false;
        FlushStockNanoIfOverlaps(visible);
        const auto index=static_cast<unsigned>(g_layers.size());
        Layer layer;
        layer.unit=SpriteStyle(*base,gaf.width,gaf.height,gaf.key,false,false,{});
        layer.sprite=std::move(sprite);
        layer.rect=input;
        RECT local=visible;OffsetRect(&local,-input.left,-input.top);
        layer.mask.SetRect(gaf.width,gaf.height,local);
        layer.counted=false;layer.cpuSkipped=true;layer.gpuGraySprite=true;
        layer.grayTable=std::move(grayTable);
        const LONG left=visible.left/LayerCellSize(),right=(visible.right-1)/LayerCellSize();
        const LONG top=visible.top/LayerCellSize(),bottom=(visible.bottom-1)/LayerCellSize();
        g_layers.push_back(std::move(layer));
        try
        {
            g_layerVisits.push_back(0);
            for(LONG gy=top;gy<=bottom;++gy)for(LONG gx=left;gx<=right;++gx)
                g_layerGrid[gy*g_gridColumns+gx].push_back(index);
        }
        catch(...)
        {
            for(LONG gy=top;gy<=bottom;++gy)for(LONG gx=left;gx<=right;++gx)
            {
                auto& cell=g_layerGrid[gy*g_gridColumns+gx];
                if(!cell.empty() && cell.back()==index)cell.pop_back();
            }
            if(g_layerVisits.size()>index)g_layerVisits.pop_back();
            g_layers.pop_back();
            return false;
        }
        IncludeLatestOwnership();
        g_layerBytes+=NativeMaskCharge(gaf.width,gaf.height);
        g_tracking.placement.valid=true;
        UnionRect(&g_tracking.placement.rect,&g_tracking.placement.rect,&visible);
        return true;
#else
        (void)args;
        return false;
#endif
    }
    bool CaptureWorldSprite(const void* pixels,int pitch,const RECT& clip,int x,int y,unsigned width,unsigned height,
        const BYTE* data,BYTE key,bool compressed,bool blended,const std::shared_ptr<const std::vector<BYTE>>& blend,bool beforeSubject,bool lighting,bool independentLight,bool deferTable)
    {
        bool wider=independentLight && lighting && ModernMasks() && static_cast<size_t>(width)*height>=256;
        if((!HasCandidate() && !(wider && TrackingActive() && WorldEnabled())) || g_tracking.copied || g_retainFrame || OwnDirectPiece() || (g_currentCandidate && !beforeSubject) ||
            !InterlockedCompareExchange(&g_sceneHardware,0,0) || !InterlockedCompareExchange(&g_backendGood,0,0) || InterlockedCompareExchange(&g_forceCPU,0,0) || (!TracksPixels(pixels,pitch) && !(wider && WorldCompositionTarget(pixels,pitch))) ||
            !width || !height || width>2048 || height>2048 || static_cast<size_t>(width)*height>1024*1024 ||
            x<-16384 || x>16384 || y<-16384 || y>16384 || clip.left<-16384 || clip.left>16384 || clip.top<-16384 || clip.top>16384 || clip.right<-16384 || clip.right>16384 || clip.bottom<-16384 || clip.bottom>16384 ||
            ((blended || lighting) && !deferTable && (!blend || blend->size()!=(lighting?8192:65536))) || !HasLayerRoom() || g_layerBytes+NativeMaskCharge(width,height)>64*1024*1024)return false;
        struct SpriteTimer {LARGE_INTEGER begin;SpriteTimer(){QueryPerformanceCounter(&begin);}~SpriteTimer(){g_spriteSnapshotMs+=Since(begin);}} spriteTimer;
        const Unit* base=(g_currentCandidate && g_candidate.unit && !g_candidate.hasLineRgba)?g_candidate.unit.get():CurrentPaletteUnit();
        if(!base && wider)
        {
            if(!g_lightFrameStyle){auto anchor=std::make_shared<Unit>();if(!ModelCapture::WorldPalette(anchor->palette))return false;anchor->width=anchor->height=1;anchor->stockSurfaces=false;anchor->skinned=OverlaySkeleton();g_lightFrameStyle=anchor;}
            base=g_lightFrameStyle.get();
        }
        if(!base)return false;
        uintptr_t offset=reinterpret_cast<uintptr_t>(pixels)-reinterpret_cast<uintptr_t>(g_tracking.pixels);int ox=static_cast<int>(offset%pitch),oy=static_cast<int>(offset/pitch);
        x+=ox;y+=oy;RECT input={x,y,x+static_cast<LONG>(width),y+static_cast<LONG>(height)},bounds={clip.left+ox,clip.top+oy,clip.right+ox+1,clip.bottom+oy+1},visible={},frame={0,0,static_cast<LONG>(g_tracking.canvasWidth),static_cast<LONG>(g_tracking.canvasHeight)};
        if(!IntersectRect(&visible,&input,&bounds) || !IntersectRect(&visible,&visible,&frame))return false;
        bool overlap=MayOverlap(g_tracking.pixels,g_tracking.pitch,visible.left,visible.top,visible.right,visible.bottom);if(!overlap && !wider)return false;
        auto sprite=OwnSprite(width,height,key,data,compressed);if(!sprite)return false;
        if(lighting && !sprite->lightCompatible)return false;
        if(TightSpriteOwnership())
        {
            RECT occupied=sprite->visible;OffsetRect(&occupied,x,y);
            if(!IntersectRect(&visible,&visible,&occupied))return false;
        }
        auto table=blend;
        if(deferTable && (blended || lighting))table=lighting?ModelCapture::LightTable():ModelCapture::BlendTable();
        if((blended || lighting) && (!table || table->size()!=(lighting?8192:65536)))return false;
        auto unit=SpriteStyle(*base,width,height,key,blended,lighting,table);
        Layer layer;
#ifdef TADR_MODEL_TEST
        if(!g_testLegacySpriteCapture)
#endif
        layer=TakeLayer(g_spritePool,g_spritePoolBytes);
        layer.identity=nullptr;layer.serial=0;layer.unit=unit;layer.sprite=std::move(sprite);layer.rect=input;layer.draw=true;layer.counted=false;layer.cpuSkipped=true;layer.preview=false;layer.nano=-1;layer.spriteMode=lighting?2:blended?1:0;
        size_t area=static_cast<size_t>(width)*height;layer.background.clear();layer.softwarePixels.clear();layer.softwareMask.clear();layer.softwareTiles.clear();
        RECT local=visible;OffsetRect(&local,-x,-y);
#ifdef TADR_MODEL_TEST
        if(g_testLegacySpriteCapture || !ModernEffectCapture()){layer.background.assign(area,0);layer.mask.assign(area,0);for(LONG row=visible.top;row<visible.bottom;++row)memset(layer.mask.data()+static_cast<size_t>(row-y)*width+visible.left-x,255,visible.right-visible.left);}
        else
#endif
        layer.mask.SetRect(width,height,local);
        if(!g_candidateReady){static_cast<Layer&>(g_candidate)=layer;g_candidate.width=g_tracking.canvasWidth;g_candidate.height=g_tracking.canvasHeight;g_candidate.frame=g_tracking.placement.frame;g_candidate.displayEpoch=g_composingEpoch;g_candidateReady=true;}
        if(wider && !overlap){++g_independentLights;g_independentLightPixels+=static_cast<uint64_t>(width)*height;}
        FlushStockNanoIfOverlaps(visible);
        unsigned index=static_cast<unsigned>(g_layers.size());g_layerBytes+=NativeMaskCharge(width,height);g_layers.push_back(std::move(layer));g_layerVisits.push_back(0);IncludeLatestOwnership();
        for(LONG gy=visible.top/LayerCellSize();gy<=(visible.bottom-1)/LayerCellSize();++gy)for(LONG gx=visible.left/LayerCellSize();gx<=(visible.right-1)/LayerCellSize();++gx)g_layerGrid[gy*g_gridColumns+gx].push_back(index);
        g_tracking.placement.valid=true;UnionRect(&g_tracking.placement.rect,&g_tracking.placement.rect,&visible);MarkOmittedBase();
        static unsigned captures=0;if(++captures<=3 || captures%10000==0)Log("WORLD-SPRITE captured=%u size=%ux%u compressed=%u blended=%u lighting=%u beforeSubject=%u cpuDraw=omitted",captures,width,height,compressed,blended,lighting,beforeSubject);
        return true;
    }
    void RecordStockWorldSprite(const void* pixels,int pitch,unsigned width,unsigned height,bool light)
    {
        if(!TrackingActive() || g_tracking.copied || g_retainFrame || !WorldCompositionTarget(pixels,pitch) || !width || !height || width>2048 || height>2048)return;
        ++g_stockWorldSprites;g_stockWorldPixels+=static_cast<uint64_t>(width)*height;
        if(light){++g_stockWorldLights;g_stockLightPixels+=static_cast<uint64_t>(width)*height;}
    }
    bool OwnBattleSprite(BattleDraw& sprite)
    {
        if(!sprite.data || !sprite.width || !sprite.height || sprite.width>2048 ||
            sprite.height>2048 || size_t(sprite.width)*sprite.height>1024*1024)return false;
        auto asset=OwnSprite(sprite.width,sprite.height,sprite.key,sprite.data,sprite.compressed,true);
        if(!asset || (sprite.mode==BattleSpriteMode::Light && !asset->lightCompatible))return false;
        sprite.asset=std::move(asset);
        sprite.data=nullptr;
        return true;
    }
    bool NativeVulkanActive()
    {
#if HARDWARE_RENDERER_ENABLE
        return InterlockedCompareExchange(&g_nativeVulkanActive,0,0)!=0;
#else
        return false;
#endif
    }
    bool IsIntegratedOnlyGpu()
    {
#if HARDWARE_RENDERER_ENABLE && !defined(TADR_MODEL_TEST)
        if(TDrawDisplayStartupBackend()!=TDRAW_BACKEND_VULKAN)return false;
        return TDrawVulkan::IsIntegratedOnlyGpu();
#else
        return false;
#endif
    }
#if HARDWARE_RENDERER_ENABLE && !defined(TADR_MODEL_TEST)
    static bool EngineCursorHidden()
    {
        __try
        {
            const TAProgramStruct* program=*TAProgramStruct_PtrPtr;
            if(!program)return false;
            return program->PointerByFlip==0 || program->PointerShown==0 || program->Cursor==nullptr;
        }
        __except(EXCEPTION_EXECUTE_HANDLER){return false;}
    }
#endif
    const volatile LONG* HardwareCursorSkipGate()
    {
#if HARDWARE_RENDERER_ENABLE && !defined(TADR_MODEL_TEST)
        return TDrawDisplayHardwareCursorFlag();
#else
        return nullptr;
#endif
    }
    const volatile LONG* HardwareCursorObserveGate()
    {
#if HARDWARE_RENDERER_ENABLE && !defined(TADR_MODEL_TEST)
        return &g_hwCursorObserveFlip;
#else
        return nullptr;
#endif
    }
    bool HandleEngineCursorBlit(int hotX,int hotY,unsigned width,unsigned height,
        const BYTE* data,BYTE key,bool compressed)
    {
#if HARDWARE_RENDERER_ENABLE && !defined(TADR_MODEL_TEST)
        const DWORD now=GetTickCount();
        if(g_dialogCursorActive && static_cast<LONG>(now-g_dialogCursorHoldUntil)>=0)
            g_dialogCursorActive=false;
        const bool eligible=InterlockedCompareExchange(&g_sessionActive,0,0)!=0 &&
            InterlockedCompareExchange(&g_sceneHardware,0,0)!=0 &&
            NativeVulkanActive() && !g_dialogCursorActive;
        const bool wasActive=TDrawDisplayGetHardwareCursor()!=nullptr;
        if(!eligible)
        {
            if(wasActive){g_hwCursorPendingClearLocal=true;g_hwCursorPendingClearGen=TDrawDisplayHardwareCursorGen();}
            return false;
        }
        if(!wasActive && g_hwCursorBackoffUntil && static_cast<LONG>(now-g_hwCursorBackoffUntil)<0)
            return false;
        if(!width || !height || width>128 || height>128 || !data)
        {
            g_hwCursorBackoffUntil=now+250;
            if(wasActive){g_hwCursorPendingClearLocal=true;g_hwCursorPendingClearGen=TDrawDisplayHardwareCursorGen();}
            return false;
        }
        auto sprite=OwnSprite(width,height,key,data,compressed);
        if(!sprite)
        {
            g_hwCursorBackoffUntil=now+250;
            if(wasActive){g_hwCursorPendingClearLocal=true;g_hwCursorPendingClearGen=TDrawDisplayHardwareCursorGen();}
            return false;
        }
        if(TDrawDisplaySetHardwareCursor(sprite->cacheSerial,sprite->pixels.data(),
            sprite->width,sprite->height,sprite->key,hotX,hotY))
        {
            g_hwCursorPendingClearLocal=false;
            g_hwCursorPendingClearGen=0;
            g_hwCursorBackoffUntil=0;
            InterlockedExchange(&g_hwCursorClearStockStamp,0);
            InterlockedExchange(&g_hwCursorClearStockGen,0);
            return true;
        }
        g_hwCursorBackoffUntil=now+250;
        if(TDrawDisplayGetHardwareCursor()!=nullptr)
        {
            g_hwCursorPendingClearLocal=true;
            g_hwCursorPendingClearGen=TDrawDisplayHardwareCursorGen();
        }
        return false;
#else
        (void)hotX;(void)hotY;(void)width;(void)height;(void)data;(void)key;(void)compressed;
        return false;
#endif
    }
    void NoteDialogCursor()
    {
#if HARDWARE_RENDERER_ENABLE && !defined(TADR_MODEL_TEST)
        g_dialogCursorActive=true;
        g_dialogCursorHoldUntil=GetTickCount()+250;
        if(TDrawDisplayGetHardwareCursor()!=nullptr)
        {
            g_hwCursorPendingClearLocal=true;
            g_hwCursorPendingClearGen=TDrawDisplayHardwareCursorGen();
        }
#endif
    }
    bool CanCaptureSimulation()
    {
        return g_ownedConnect && InterlockedCompareExchange(&g_sceneHardware,0,0) &&
            InterlockedCompareExchange(&g_sessionActive,0,0) && InterlockedCompareExchange(&g_backendGood,0,0) &&
            !InterlockedCompareExchange(&g_forceCPU,0,0);
    }
    bool CaptureBattlePass(const void* pixels,int pitch,const RECT& clip,
                                 const std::vector<BattleDraw>& commands,BattlePass pass)
    {
        const bool allowBootstrap=(pass==BattlePass::Projectiles || pass==BattlePass::Explosions) &&
            NativeVulkanActive() && WantsEffect(pixels,pitch);
        if(((!HasCandidate() || g_layers.empty()) && !allowBootstrap) || !CanReplaceCPU() ||
            (pass==BattlePass::Projectiles && !NativeVulkanActive()) ||
            pixels!=g_tracking.pixels || pitch!=g_tracking.pitch || commands.empty() || commands.size()>36000 ||
            clip.left<0 || clip.top<0 || clip.right>=static_cast<LONG>(g_tracking.canvasWidth) ||
            clip.bottom>=static_cast<LONG>(g_tracking.canvasHeight) || clip.left>clip.right || clip.top>clip.bottom)return false;

        // Stage the entire painter-ordered pass and reserve every destination
        // before omitting the stock draw. Flashes, meshes and sprites share it.
        FlushStockNano();
        struct StagedDraw {Layer layer;RECT visible;};
        static std::vector<StagedDraw> staged;
        static std::vector<unsigned> needed,touched;
        struct ClearStaging
        {
            std::vector<StagedDraw>& staged;
            std::vector<unsigned>& needed;
            std::vector<unsigned>& touched;
            ~ClearStaging()
            {
                staged.clear();
                for(unsigned cell:touched)needed[cell]=0;
                touched.clear();
            }
        } clear{staged,needed,touched};
        Unit fallbackBase;
        const Unit* basePtr=CurrentPaletteUnit();
        if(!basePtr)
        {
            if(!allowBootstrap)return false;
            if(ModelCapture::WorldPalette(fallbackBase.palette))
            {
                memcpy(g_lastFramePalette,fallbackBase.palette,sizeof(g_lastFramePalette));
                g_lastFramePaletteValid=true;
            }
            else if(g_lastFramePaletteValid)
            {
                memcpy(fallbackBase.palette,g_lastFramePalette,sizeof(fallbackBase.palette));
            }
            else return false;
            basePtr=&fallbackBase;
        }
        const Unit& base=*basePtr;
        std::shared_ptr<const std::vector<BYTE>> lightTable,blendTable;
        const RECT allowed={clip.left,clip.top,clip.right+1,clip.bottom+1};
        size_t charge=0;
        unsigned lights=0,models=0;
        auto visitCells=[&](const RECT& bounds,const auto& visit)
        {
            for(LONG y=bounds.top/LayerCellSize();y<=(bounds.bottom-1)/LayerCellSize();++y)
                for(LONG x=bounds.left/LayerCellSize();x<=(bounds.right-1)/LayerCellSize();++x)
                    visit(size_t(y)*g_gridColumns+x);
        };
        needed.resize(g_layerGrid.size(),0);
        for(const auto& c:commands)
        {
            if(c.x< -65536 || c.y< -65536 || c.x>65536 || c.y>65536)return false;
            Layer layer;
            RECT visible={};
            bool light=false;
            if(c.isLine)
            {
                if(pass!=BattlePass::Projectiles || c.x1< -65536 || c.y1< -65536 || c.x1>65536 || c.y1>65536)return false;
                LONG minX=(std::min)(c.x,c.x1),maxX=(std::max)(c.x,c.x1);
                LONG minY=(std::min)(c.y,c.y1),maxY=(std::max)(c.y,c.y1);
                if(c.lineBoltLerp)
                {
                    const float hdx=(c.motion && c.motion->interpolate)?c.motion->dx:0.f;
                    const float hdy=(c.motion && c.motion->interpolate)?c.motion->dy:0.f;
                    const float tdx=(c.tailMotion && c.tailMotion->interpolate)?c.tailMotion->dx:0.f;
                    const float tdy=(c.tailMotion && c.tailMotion->interpolate)?c.tailMotion->dy:0.f;
                    const float d0x=tdx+(hdx-tdx)*c.lineU0;
                    const float d0y=tdy+(hdy-tdy)*c.lineU0;
                    const float d1x=tdx+(hdx-tdx)*c.lineU1;
                    const float d1y=tdy+(hdy-tdy)*c.lineU1;
                    minX=(std::min)(minX,static_cast<LONG>(floorf(c.x-d0x)));
                    maxX=(std::max)(maxX,static_cast<LONG>(ceilf(c.x-d0x)));
                    minY=(std::min)(minY,static_cast<LONG>(floorf(c.y-d0y)));
                    maxY=(std::max)(maxY,static_cast<LONG>(ceilf(c.y-d0y)));
                    minX=(std::min)(minX,static_cast<LONG>(floorf(c.x1-d1x)));
                    maxX=(std::max)(maxX,static_cast<LONG>(ceilf(c.x1-d1x)));
                    minY=(std::min)(minY,static_cast<LONG>(floorf(c.y1-d1y)));
                    maxY=(std::max)(maxY,static_cast<LONG>(ceilf(c.y1-d1y)));
                }
                else
                {
                    if(c.motion && c.motion->interpolate)
                    {
                        const LONG px0=static_cast<LONG>(floorf(c.x-c.motion->dx));
                        const LONG py0=static_cast<LONG>(floorf(c.y-c.motion->dy));
                        const LONG px0c=static_cast<LONG>(ceilf(c.x-c.motion->dx));
                        const LONG py0c=static_cast<LONG>(ceilf(c.y-c.motion->dy));
                        minX=(std::min)(minX,px0);maxX=(std::max)(maxX,px0c);
                        minY=(std::min)(minY,py0);maxY=(std::max)(maxY,py0c);
                    }
                    if(c.tailMotion && c.tailMotion->interpolate)
                    {
                        const LONG px1=static_cast<LONG>(floorf(c.x1-c.tailMotion->dx));
                        const LONG py1=static_cast<LONG>(floorf(c.y1-c.tailMotion->dy));
                        const LONG px1c=static_cast<LONG>(ceilf(c.x1-c.tailMotion->dx));
                        const LONG py1c=static_cast<LONG>(ceilf(c.y1-c.tailMotion->dy));
                        minX=(std::min)(minX,px1);maxX=(std::max)(maxX,px1c);
                        minY=(std::min)(minY,py1);maxY=(std::max)(maxY,py1c);
                    }
                }
                RECT bounds={minX-3,minY-3,maxX+4,maxY+4};
                if(!IntersectRect(&visible,&bounds,&allowed))continue;
                const unsigned lw=static_cast<unsigned>(visible.right-visible.left);
                const unsigned lh=static_cast<unsigned>(visible.bottom-visible.top);
                if(!lw || !lh || lw>8192 || lh>8192)return false;
                layer.rect=visible;
                layer.unit=LineStyle(lw,lh,ModelOptions::Scale(),ModelOptions::ScaleY());
                layer.lineColor=c.lineColor;
                layer.lineRgba=base.palette[c.lineColor];
                layer.hasLineRgba=true;
                layer.lineX0=c.x;layer.lineY0=c.y;layer.lineX1=c.x1;layer.lineY1=c.y1;
                layer.lineMotion=c.motion;
                layer.lineTailMotion=c.tailMotion;
                layer.lineInterp=true;
                layer.lineBoltLerp=c.lineBoltLerp;
                layer.lineU0=c.lineU0;
                layer.lineU1=c.lineU1;
            }
            else if(c.model)
            {
                if((pass!=BattlePass::Explosions && pass!=BattlePass::Projectiles) || !c.model->skinned || !Valid(*c.model))return false;
                const Unit& model=*c.model;
                const LONG left=c.x-model.hotX,top=c.y-model.hotY;
                layer.rect={left,top,left+static_cast<LONG>(model.width),top+static_cast<LONG>(model.height)};
                if(!IntersectRect(&visible,&layer.rect,&allowed))continue;
                layer.unit=c.model;
                layer.effect=true;
                layer.serial=++g_effectSerial;
                ++models;
            }
            else
            {
                if(!c.width || !c.height || c.width>2048 || c.height>2048 ||
                    size_t(c.width)*c.height>1024*1024 || (!c.data && !c.asset))return false;
                layer.rect={c.x,c.y,c.x+static_cast<LONG>(c.width),c.y+static_cast<LONG>(c.height)};
                if(!IntersectRect(&visible,&layer.rect,&allowed))continue;
                light=c.mode==BattleSpriteMode::Light;
                const bool blended=c.mode==BattleSpriteMode::Blended;
                auto sprite=c.asset?c.asset:OwnSprite(c.width,c.height,c.key,c.data,c.compressed,true);
                if(!sprite || (light && !sprite->lightCompatible))return false;
                RECT occupied=sprite->visible;
                OffsetRect(&occupied,c.x,c.y);
                if(!IntersectRect(&visible,&visible,&occupied))continue;
                if(light && !lightTable)
                {
                    lightTable=ModelCapture::LightTable();
                    if(!lightTable || lightTable->size()!=8192)return false;
                }
                if(blended && !blendTable)
                {
                    blendTable=ModelCapture::BlendTable();
                    if(!blendTable || blendTable->size()!=65536)return false;
                }
                layer.unit=SpriteStyle(base,c.width,c.height,c.key,blended,light,light?lightTable:blendTable);
                layer.sprite=std::move(sprite);
                layer.spriteMode=light?2:blended?1:0;
                if(c.motion && c.motion->interpolate &&
                    layer.rect.left>=allowed.left && layer.rect.top>=allowed.top &&
                    layer.rect.right<=allowed.right && layer.rect.bottom<=allowed.bottom)
                {
                    const float dy=c.motionShadow?c.motion->shadowDy:c.motion->dy;
                    const LONG sL=static_cast<LONG>(floorf(layer.rect.left-c.motion->dx));
                    const LONG sT=static_cast<LONG>(floorf(layer.rect.top-dy));
                    const LONG sR=static_cast<LONG>(ceilf(layer.rect.right-c.motion->dx));
                    const LONG sB=static_cast<LONG>(ceilf(layer.rect.bottom-dy));
                    if(sL>=allowed.left && sT>=allowed.top && sR<=allowed.right && sB<=allowed.bottom)
                    {
                        layer.spriteMotion=c.motion;
                        layer.spriteShadow=c.motionShadow;
                    }
                }
            }
            const auto bytes=(layer.lineColor>=0)?size_t(256):NativeMaskCharge(layer.unit->width,layer.unit->height);
            if(g_layerBytes+charge+bytes>64*1024*1024 || g_layers.size()+staged.size()>=MaxWorldLayers)return false;
            layer.counted=false;
            layer.cpuSkipped=true;
            RECT local=visible;
            OffsetRect(&local,-layer.rect.left,-layer.rect.top);
            if(layer.spriteMotion)local={0,0,static_cast<LONG>(layer.unit->width),static_cast<LONG>(layer.unit->height)};
            layer.mask.SetRect(layer.unit->width,layer.unit->height,local);
            visitCells(visible,[&](size_t cell)
            {
                if(!needed[cell])touched.push_back(static_cast<unsigned>(cell));
                ++needed[cell];
            });
            staged.push_back({std::move(layer),visible});charge+=bytes;if(light)++lights;
        }
        if(staged.empty())return pass==BattlePass::Projectiles;
        const size_t before=g_layers.size(),after=before+staged.size();
        auto reserveAdditional=[](auto& values,size_t count)
        {
            const size_t required=values.size()+count;
            if(required>values.capacity())values.reserve((std::max)(required,(std::min)(MaxWorldLayers,static_cast<unsigned>(values.capacity()*2))));
        };
        static_assert(std::is_nothrow_move_constructible<Layer>::value,"committing a battle batch must not allocate");
        reserveAdditional(g_layers,staged.size());reserveAdditional(g_layerVisits,staged.size());
        for(unsigned cell:touched)reserveAdditional(g_layerGrid[cell],needed[cell]);
        const bool extend=g_ownershipReady && g_ownershipLayers==before;
        for(auto& item:staged)
        {
            const unsigned index=static_cast<unsigned>(g_layers.size());
            const RECT& visible=item.visible;
            visitCells(visible,[&](size_t cell){g_layerGrid[cell].push_back(index);});
            if(extend)SetOwnershipRect(visible,255);
            UnionRect(&g_tracking.placement.rect,&g_tracking.placement.rect,&visible);
            g_layers.push_back(std::move(item.layer));g_layerVisits.push_back(0);
        }
        if(extend)g_ownershipLayers=after;else IncludeLatestOwnership();
        if(!g_candidateReady && !g_layers.empty())
        {
            static_cast<Layer&>(g_candidate)=g_layers.front();
            g_candidate.width=g_tracking.placement.width;
            g_candidate.height=g_tracking.placement.height;
            g_candidate.frame=g_tracking.placement.frame;
            g_candidate.displayEpoch=g_composingEpoch;
            g_candidateReady=true;
            SyncFastRectGate();
        }
        g_tracking.placement.valid=true;g_layerBytes+=charge;
        if(pass==BattlePass::Particles)
        {
            ++g_particleBatches;
            g_particleSprites+=static_cast<unsigned>(staged.size());
        }
        else
        {
            g_battleFlashes+=lights;
            g_battleModels+=models;
            g_battleSprites+=static_cast<unsigned>(staged.size())-lights-models;
            if(pass==BattlePass::Flashes)++g_battleFlashPasses;else ++g_battleFullPasses;
        }
        MarkOmittedBase();
        return true;
    }
    bool WantsEffect(const void* pixels,int pitch)
    {
        if(!TrackingActive() || g_tracking.copied || g_retainFrame || g_currentCandidate || OwnDirectPiece() || !WorldEnabled() ||
            !InterlockedCompareExchange(&g_sceneHardware,0,0) || !InterlockedCompareExchange(&g_backendGood,0,0) || InterlockedCompareExchange(&g_forceCPU,0,0))return false;
        uintptr_t base=reinterpret_cast<uintptr_t>(g_tracking.pixels),target=reinterpret_cast<uintptr_t>(pixels);
        return base && pixels && target>=base && target-base<static_cast<size_t>(g_tracking.pitch)*g_tracking.placement.height && pitch==g_tracking.pitch;
    }
    bool CaptureEffect(Unit&& unit,const void* pixels,int pitch,const RECT& clip,int x,int y,bool shadow)
    {
        bool eligible=shadow?CanCaptureSubject(pixels,pitch) && g_currentCandidate:WantsEffect(pixels,pitch);
        if(!eligible || !Valid(unit) || !unit.skinned || !HasLayerRoom() || g_layerBytes+NativeMaskCharge(unit.width,unit.height)>64*1024*1024)return false;
        uintptr_t base=reinterpret_cast<uintptr_t>(g_tracking.pixels),target=reinterpret_cast<uintptr_t>(pixels);
        if(!base || target<base || target-base>=static_cast<size_t>(g_tracking.pitch)*g_tracking.placement.height || pitch!=g_tracking.pitch)return false;
        int ox=static_cast<int>((target-base)%pitch),oy=static_cast<int>((target-base)/pitch);x+=ox;y+=oy;
        Layer layer=TakeLayer(g_effectPool,g_effectPoolBytes);layer.counted=false;layer.effect=true;layer.cpuSkipped=true;
        layer.rect={x-unit.hotX,y-unit.hotY,x-unit.hotX+static_cast<LONG>(unit.width),y-unit.hotY+static_cast<LONG>(unit.height)};
        RECT visible={},bounds={clip.left+ox,clip.top+oy,clip.right+ox+1,clip.bottom+oy+1},frame={0,0,static_cast<LONG>(g_tracking.placement.width),static_cast<LONG>(g_tracking.placement.height)};
        if(!IntersectRect(&visible,&layer.rect,&bounds) || !IntersectRect(&visible,&visible,&frame))return shadow;
        FlushStockNanoIfOverlaps(visible);
        size_t area=static_cast<size_t>(unit.width)*unit.height;layer.background.clear();RECT local=visible;OffsetRect(&local,-layer.rect.left,-layer.rect.top);layer.mask.SetRect(unit.width,unit.height,local);
        layer.serial=++g_effectSerial;layer.unit=std::make_shared<const Unit>(std::move(unit));
        if(!g_candidateReady){static_cast<Layer&>(g_candidate)=layer;g_candidate.width=g_tracking.placement.width;g_candidate.height=g_tracking.placement.height;g_candidate.frame=g_tracking.placement.frame;g_candidate.displayEpoch=g_composingEpoch;}
        unsigned index=static_cast<unsigned>(g_layers.size());g_layerBytes+=NativeMaskCharge(layer.unit->width,layer.unit->height);g_layers.push_back(std::move(layer));g_layerVisits.push_back(0);IncludeLatestOwnership();
        for(LONG gy=visible.top/LayerCellSize();gy<=(visible.bottom-1)/LayerCellSize();++gy)for(LONG gx=visible.left/LayerCellSize();gx<=(visible.right-1)/LayerCellSize();++gx)g_layerGrid[gy*g_gridColumns+gx].push_back(index);
        g_tracking.placement.valid=true;UnionRect(&g_tracking.placement.rect,&g_tracking.placement.rect,&visible);g_candidateReady=true;MarkOmittedBase();SyncFastRectGate();
        static unsigned captured=0;if(!shadow && (++captured<=3 || captured%10000==0))Log("EFFECT-MODEL captured=%u vertices=%u cpuVertexAndRaster=omitted",captured,static_cast<unsigned>(g_layers.back().unit->skinned->mesh->vertices.size()));
        return true;
    }
    bool BeginPreview(Unit&& unit,const void* identity,int x,int y,const RECT& clip,const void* target,int pitch)
    {
        FlushStockNano();
        if(!TrackingActive() || (g_tracking.copied && !g_tracking.copyFinished) || g_retainFrame || g_currentCandidate || !WorldEnabled() || !InterlockedCompareExchange(&g_sceneHardware,0,0) || !Valid(unit))return false;
        const void* expected=g_tracking.copied?g_tracking.display:g_tracking.pixels;int expectedPitch=g_tracking.copied?g_tracking.displayPitch:g_tracking.pitch;
        if(!target){target=expected;pitch=expectedPitch;}if(target!=expected || pitch!=expectedPitch)
        {static unsigned mismatches=0;if(++mismatches<=3)Log("PREVIEW targetMismatch copied=%u target=%p expected=%p pitch=%d expectedPitch=%d",g_tracking.copied,target,expected,pitch,expectedPitch);return false;}
        size_t area=static_cast<size_t>(unit.width)*unit.height;if(!HasLayerRoom() || g_layerBytes+area*4>64*1024*1024)return false;
        Layer layer;layer.identity=identity;layer.counted=false;layer.preview=true;layer.rect={x-unit.hotX,y-unit.hotY,x-unit.hotX+static_cast<LONG>(unit.width),y-unit.hotY+static_cast<LONG>(unit.height)};
        RECT visible={},frame={0,0,static_cast<LONG>(g_tracking.placement.width),static_cast<LONG>(g_tracking.placement.height)};
        if(!IntersectRect(&visible,&layer.rect,&clip) || !IntersectRect(&visible,&visible,&frame))return false;
        layer.background.assign(static_cast<size_t>(unit.width)*unit.height,0);layer.mask.assign(layer.background.size(),0);
        layer.softwarePixels.assign(layer.background.size(),0);layer.softwareMask.assign(layer.background.size(),0);
        std::vector<BYTE> pixels(static_cast<size_t>(visible.right-visible.left)*(visible.bottom-visible.top));
        if(!CopyRows(pixels.data(),static_cast<const BYTE*>(target),pitch,visible))return false;
        for(int row=visible.top;row<visible.bottom;++row)
        {
            size_t at=static_cast<size_t>(row-layer.rect.top)*unit.width+visible.left-layer.rect.left;
            memcpy(layer.background.data()+at,pixels.data()+static_cast<size_t>(row-visible.top)*(visible.right-visible.left),visible.right-visible.left);memset(layer.mask.data()+at,255,visible.right-visible.left);
        }
        static unsigned long long previewSerial=1ull<<63;
        layer.unit=std::make_shared<const Unit>(std::move(unit));layer.serial=++previewSerial;
        if(!g_candidateReady)
        {
            static_cast<Layer&>(g_candidate)=layer;g_candidate.width=g_tracking.placement.width;g_candidate.height=g_tracking.placement.height;
            g_candidate.frame=g_tracking.placement.frame;g_candidate.displayEpoch=g_composingEpoch;
        }
        unsigned index=static_cast<unsigned>(g_layers.size());g_layerBytes+=area*4;g_layers.push_back(std::move(layer));g_layerVisits.push_back(0);IncludeLatestOwnership();
        g_identifiedOverlay=g_identifiedOverlay || identity!=nullptr;
        const RECT& r=g_layers.back().rect;
        for(LONG gy=(std::max)(0L,r.top/LayerCellSize());gy<=(std::min)(static_cast<LONG>(g_gridRows-1),(r.bottom-1)/LayerCellSize());++gy)
            for(LONG gx=(std::max)(0L,r.left/LayerCellSize());gx<=(std::min)(static_cast<LONG>(g_gridColumns-1),(r.right-1)/LayerCellSize());++gx)g_layerGrid[gy*g_gridColumns+gx].push_back(index);
        g_tracking.placement.valid=true;UnionRect(&g_tracking.placement.rect,&g_tracking.placement.rect,&r);
        g_candidateReady=true;g_previewDrawing=true;g_previewPixels=target;g_previewPitch=pitch;g_fastRectGate.active=0;g_fastRectGate.gafFastActive=0;return true;
    }
    void EndPreview(){g_previewDrawing=false;g_previewPixels=nullptr;g_previewPitch=0;SyncFastRectGate();}
    bool CapturePreviewImage(const void* pixels,int pitch,const RECT& clip,int x,int y,unsigned width,unsigned height,const BYTE* source,BYTE key,bool compressed)
    {
        if(!g_previewDrawing || g_layers.empty() || !g_layers.back().preview || pixels!=g_previewPixels || pitch!=g_previewPitch || compressed || !source || width>2048 || height>2048)return false;
        ObserveBlit(pixels,g_tracking.canvasWidth,g_tracking.canvasHeight,pitch,clip,x,y,width,height,0,false,0,0,key,source,false);
        g_layers.back().cpuSkipped=true;MarkOmittedBase();
        static unsigned previewBlits=0;if(++previewBlits<=3 || previewBlits%10000==0)Log("PREVIEW cpuBlitOmitted=%u size=%ux%u wireAA=native",previewBlits,width,height);return true;
    }
    bool ReadStockLineArgs(const DWORD* args,NativeStockDraws::Target& target,int& x0,int& y0,int& x1,int& y1,BYTE& color)
    {
        __try
        {
            const auto* targetPtr=reinterpret_cast<const NativeStockDraws::Target*>(args[1]);
            if(!targetPtr)return false;
            target=*targetPtr;
            x0=static_cast<int>(args[2]);
            y0=static_cast<int>(args[3]);
            x1=static_cast<int>(args[4]);
            y1=static_cast<int>(args[5]);
            color=static_cast<BYTE>(args[6]&255u);
            return true;
        }
        __except(EXCEPTION_EXECUTE_HANDLER){return false;}
    }
    bool CaptureStockLine(const DWORD* args)
    {
#if HARDWARE_RENDERER_ENABLE
        if(!InterlockedCompareExchange(&g_nativeVulkanActive,0,0) || !HasCandidate() || g_currentCandidate ||
            OwnDirectPiece() || g_tracking.copied || g_retainFrame || !g_allUnits || !g_sceneHardware ||
            !g_backendGood || g_forceCPU || g_layers.empty() || !HasLayerRoom())return false;
        NativeStockDraws::Target target={};
        int x0=0,y0=0,x1=0,y1=0;
        BYTE color=0;
        if(!ReadStockLineArgs(args,target,x0,y0,x1,y1,color))return false;
        if(!target.pixels || target.pitch!=g_tracking.pitch ||
            x0<-16384 || x0>16384 || y0<-16384 || y0>16384 ||
            x1<-16384 || x1>16384 || y1<-16384 || y1>16384 ||
            target.clip.left<-16384 || target.clip.left>16384 || target.clip.top<-16384 || target.clip.top>16384 ||
            target.clip.right<-16384 || target.clip.right>16384 || target.clip.bottom<-16384 || target.clip.bottom>16384)return false;
        const uintptr_t base=reinterpret_cast<uintptr_t>(g_tracking.pixels);
        const uintptr_t address=reinterpret_cast<uintptr_t>(target.pixels);
        if(address<base || address-base>=static_cast<size_t>(target.pitch)*g_tracking.canvasHeight)return false;
        const int ox=static_cast<int>((address-base)%target.pitch);
        const int oy=static_cast<int>((address-base)/target.pitch);
        x0+=ox;x1+=ox;y0+=oy;y1+=oy;
        RECT allowed={target.clip.left+ox,target.clip.top+oy,target.clip.right+ox+1,target.clip.bottom+oy+1};
        const RECT frame={0,0,static_cast<LONG>(g_tracking.canvasWidth),static_cast<LONG>(g_tracking.canvasHeight)};
        if(!IntersectRect(&allowed,&allowed,&frame))return true;
        RECT lineBox={(std::min)(x0,x1),(std::min)(y0,y1),(std::max)(x0,x1)+1,(std::max)(y0,y1)+1};
        if(!IntersectRect(&lineBox,&lineBox,&allowed))return true;
        if(EmptyOwnership(lineBox))return false;
        RECT bounds={lineBox.left-1,lineBox.top-1,lineBox.right+1,lineBox.bottom+1};
        if(!IntersectRect(&bounds,&bounds,&allowed))return true;
        const unsigned width=static_cast<unsigned>(bounds.right-bounds.left);
        const unsigned height=static_cast<unsigned>(bounds.bottom-bounds.top);
        if(!width || !height || width>8192 || height>8192)return false;
        const size_t charge=256u;
        if(g_layerBytes+charge>64*1024*1024)return false;
        const DWORD* activePal=CurrentLayerPalette();
        if(!activePal)return false;
        const DWORD rgba=activePal[color];
        FlushStockNanoIfOverlaps(bounds);
        const unsigned index=static_cast<unsigned>(g_layers.size());
        Layer line;
        line.unit=LineStyle(width,height,ModelOptions::Scale(),ModelOptions::ScaleY());
        line.rect=bounds;line.counted=false;line.cpuSkipped=true;
        line.lineColor=color;line.lineRgba=rgba;line.hasLineRgba=true;
        line.lineX0=x0;line.lineY0=y0;line.lineX1=x1;line.lineY1=y1;
        line.mask.SetRect(width,height,RECT{0,0,static_cast<LONG>(width),static_cast<LONG>(height)});
        const LONG left=bounds.left/LayerCellSize(),right=(bounds.right-1)/LayerCellSize();
        const LONG top=bounds.top/LayerCellSize(),bottom=(bounds.bottom-1)/LayerCellSize();
        g_layers.push_back(std::move(line));
        try
        {
            g_layerVisits.push_back(0);
            for(LONG y=top;y<=bottom;++y)for(LONG x=left;x<=right;++x)
                g_layerGrid[y*g_gridColumns+x].push_back(index);
        }
        catch(...)
        {
            for(LONG y=top;y<=bottom;++y)for(LONG x=left;x<=right;++x)
            {
                auto& cell=g_layerGrid[y*g_gridColumns+x];
                if(!cell.empty() && cell.back()==index)cell.pop_back();
            }
            if(g_layerVisits.size()>index)g_layerVisits.pop_back();
            g_layers.pop_back();
            return false;
        }
        g_layerBytes+=charge;
        IncludeLatestOwnership();
        g_tracking.placement.valid=true;
        UnionRect(&g_tracking.placement.rect,&g_tracking.placement.rect,&bounds);
        MarkOmittedBase();
        return true;
#else
        (void)args;
        return false;
#endif
    }
    int CaptureOrObserveStockLine(const DWORD* args)
    {
        if(!HasCandidate() || g_currentCandidate || OwnDirectPiece())return 0;
        NativeStockDraws::Target target={};
        int x0=0,y0=0,x1=0,y1=0;
        BYTE color=0;
        if(!ReadStockLineArgs(args,target,x0,y0,x1,y1,color))return -1;
        if(!target.pixels ||
            x0<-16384 || x0>16384 || y0<-16384 || y0>16384 ||
            x1<-16384 || x1>16384 || y1<-16384 || y1>16384 ||
            target.clip.left<-16384 || target.clip.left>16384 || target.clip.top<-16384 || target.clip.top>16384 ||
            target.clip.right<-16384 || target.clip.right>16384 || target.clip.bottom<-16384 || target.clip.bottom>16384)return -1;
        if(!g_tracking.copied)
        {
            if(target.pitch!=g_tracking.pitch)return 0;
            const uintptr_t base=reinterpret_cast<uintptr_t>(g_tracking.pixels);
            const uintptr_t address=reinterpret_cast<uintptr_t>(target.pixels);
            if(!base || address<base || address-base>=static_cast<size_t>(target.pitch)*g_tracking.canvasHeight)return 0;
            if(g_retainFrame)return 1;
            const int ox=static_cast<int>((address-base)%target.pitch);
            const int oy=static_cast<int>((address-base)/target.pitch);
            RECT allowed={target.clip.left+ox,target.clip.top+oy,target.clip.right+ox+1,target.clip.bottom+oy+1};
            const RECT frame={0,0,static_cast<LONG>(g_tracking.canvasWidth),static_cast<LONG>(g_tracking.canvasHeight)};
            if(!IntersectRect(&allowed,&allowed,&frame))return 1;
            RECT bounds={(std::min)(x0+ox,x1+ox),(std::min)(y0+oy,y1+oy),(std::max)(x0+ox,x1+ox)+1,(std::max)(y0+oy,y1+oy)+1};
            if(!IntersectRect(&bounds,&bounds,&allowed))return 1;
            if(EmptyOwnership(bounds))return 0;
            if(CaptureStockLine(args))return 1;
            RECT localClip={target.clip.left,target.clip.top,target.clip.right+1,target.clip.bottom+1};
            ObserveLineWrite(target.pixels,target.pitch,x0,y0,x1,y1,&localClip);
            return 0;
        }
        if(!g_tracking.copyFinished)return -1;
        if(target.pitch!=g_tracking.displayPitch)return 0;
        const uintptr_t base=reinterpret_cast<uintptr_t>(g_tracking.display);
        const uintptr_t address=reinterpret_cast<uintptr_t>(target.pixels);
        if(!base || address<base || address-base>=static_cast<size_t>(target.pitch)*g_tracking.displayHeight)return 0;
        const int ox=static_cast<int>((address-base)%target.pitch);
        const int oy=static_cast<int>((address-base)/target.pitch);
        RECT allowed={target.clip.left+ox,target.clip.top+oy,target.clip.right+ox+1,target.clip.bottom+oy+1};
        const RECT frame={0,0,static_cast<LONG>(g_tracking.displayWidth),static_cast<LONG>(g_tracking.displayHeight)};
        if(!IntersectRect(&allowed,&allowed,&frame))return 1;
        RECT bounds={(std::min)(x0+ox,x1+ox),(std::min)(y0+oy,y1+oy),(std::max)(x0+ox,x1+ox)+1,(std::max)(y0+oy,y1+oy)+1};
        if(!IntersectRect(&bounds,&bounds,&allowed))return 1;
        if(EmptyOwnership(bounds))return 0;
        if(target.pixels==g_tracking.display &&
            CaptureDisplayLine(target.pixels,target.pitch,allowed,x0,y0,x1,y1,color,true))return 1;
        RECT localClip={target.clip.left,target.clip.top,target.clip.right+1,target.clip.bottom+1};
        ObserveLineWrite(target.pixels,target.pitch,x0,y0,x1,y1,&localClip);
        return 0;
    }
    bool CaptureSelectionLineRgba(const void* pixels,int pitch,const RECT& clip,int x0,int y0,int x1,int y1,BYTE color,DWORD rgba,const std::shared_ptr<const VisualMotion::Track>& motion,const std::array<float,4>& fractions)
    {
        for(float value:fractions)if(!std::isfinite(value) || fabsf(value)>3)return false;
        if(!TrackingActive() || g_tracking.copied || g_retainFrame || g_currentCandidate || !WorldEnabled() ||
            !InterlockedCompareExchange(&g_sceneHardware,0,0) || !InterlockedCompareExchange(&g_backendGood,0,0) || InterlockedCompareExchange(&g_forceCPU,0,0) ||
            !pixels || pitch!=g_tracking.pitch || !HasLayerRoom() || x0< -16384 || x0>16384 || y0< -16384 || y0>16384 || x1< -16384 || x1>16384 || y1< -16384 || y1>16384)return false;
        uintptr_t base=reinterpret_cast<uintptr_t>(g_tracking.pixels),address=reinterpret_cast<uintptr_t>(pixels);
        if(address<base || address-base>=static_cast<size_t>(pitch)*g_tracking.canvasHeight)return false;
        int ox=static_cast<int>((address-base)%pitch),oy=static_cast<int>((address-base)/pitch);x0+=ox;x1+=ox;y0+=oy;y1+=oy;
        RECT bounds={(std::min)(x0,x1)-2,(std::min)(y0,y1)-2,(std::max)(x0,x1)+3,(std::max)(y0,y1)+3};
        if(motion){InflateRect(&bounds,motion->PadX(),motion->PadY());}
        InflateRect(&bounds,static_cast<int>(ceilf((std::max)(fabsf(fractions[0]),fabsf(fractions[2])))),static_cast<int>(ceilf((std::max)(fabsf(fractions[1]),fabsf(fractions[3])))));
        RECT allowed={clip.left+ox,clip.top+oy,clip.right+ox+1,clip.bottom+oy+1},frame={0,0,static_cast<LONG>(g_tracking.canvasWidth),static_cast<LONG>(g_tracking.canvasHeight)};
        if(!IntersectRect(&bounds,&bounds,&allowed) || !IntersectRect(&bounds,&bounds,&frame))return false;
        const unsigned width=static_cast<unsigned>(bounds.right-bounds.left),height=static_cast<unsigned>(bounds.bottom-bounds.top);
        const size_t area=static_cast<size_t>(width)*height;
        const size_t charge=NativeMaskCharge(width,height);
        if(area>1024*1024 || g_layerBytes+charge>64*1024*1024)return false;
        FlushStockNanoIfOverlaps(bounds);
        Layer line;
        line.unit=LineStyle(width,height,ModelOptions::Scale(),ModelOptions::ScaleY());
        line.rect=bounds;line.counted=false;line.cpuSkipped=true;line.lineColor=color;line.lineRgba=rgba;line.hasLineRgba=true;
        line.lineX0=x0;line.lineY0=y0;line.lineX1=x1;line.lineY1=y1;line.lineMotion=motion;line.lineFractions=fractions;
        if(PackedMasks())line.mask.SetRect(width,height,RECT{0,0,static_cast<LONG>(width),static_cast<LONG>(height)});
        else line.mask.assign(area,255);
        if(!g_candidateReady){static_cast<Layer&>(g_candidate)=line;g_candidate.width=g_tracking.canvasWidth;g_candidate.height=g_tracking.canvasHeight;g_candidate.frame=g_tracking.placement.frame;g_candidate.displayEpoch=g_composingEpoch;}
        unsigned index=static_cast<unsigned>(g_layers.size());g_layerBytes+=charge;g_layers.push_back(std::move(line));g_layerVisits.push_back(0);
        for(LONG gy=bounds.top/LayerCellSize();gy<=(bounds.bottom-1)/LayerCellSize();++gy)for(LONG gx=bounds.left/LayerCellSize();gx<=(bounds.right-1)/LayerCellSize();++gx)g_layerGrid[gy*g_gridColumns+gx].push_back(index);
        g_tracking.placement.valid=true;UnionRect(&g_tracking.placement.rect,&g_tracking.placement.rect,&bounds);g_candidateReady=true;MarkOmittedBase();IncludeLatestOwnership();return true;
    }
    bool CaptureSelectionLine(const void* pixels,int pitch,const RECT& clip,int x0,int y0,int x1,int y1,BYTE color,const DWORD* palette,const std::shared_ptr<const VisualMotion::Track>& motion,const std::array<float,4>& fractions)
    {
        if(!palette)return false;
        return CaptureSelectionLineRgba(pixels,pitch,clip,x0,y0,x1,y1,color,palette[color],motion,fractions);
    }
    bool CaptureDisplayLine(const void* pixels,int pitch,const RECT& clip,int x0,int y0,int x1,int y1,BYTE color,bool onlyIfOverlapping)
    {
        if(!TrackingActive() || !g_tracking.copied || !g_tracking.copyFinished || g_currentCandidate || g_retainFrame ||
            !InterlockedCompareExchange(&g_world,0,0) || !InterlockedCompareExchange(&g_allUnits,0,0) ||
            !InterlockedCompareExchange(&g_sceneHardware,0,0) || !InterlockedCompareExchange(&g_backendGood,0,0) ||
            InterlockedCompareExchange(&g_forceCPU,0,0) || !HasLayerRoom())return false;
        if(!g_candidateReady && g_copiedEpoch!=InterlockedCompareExchange(&g_displayEpoch,0,0))return false;
        if(!pixels || pixels!=g_tracking.display || pitch!=g_tracking.displayPitch)return false;
        if(x0<0 || x1<0 || y0<0 || y1<0 ||
            x0>=static_cast<int>(g_tracking.displayWidth) || x1>=static_cast<int>(g_tracking.displayWidth) ||
            y0>=static_cast<int>(g_tracking.displayHeight) || y1>=static_cast<int>(g_tracking.displayHeight))return false;
        const RECT lineBox={(std::min)(x0,x1),(std::min)(y0,y1),(std::max)(x0,x1)+1,(std::max)(y0,y1)+1};
        if(onlyIfOverlapping && (!g_candidateReady || g_layers.empty() || EmptyOwnership(lineBox)))return false;
        RECT bounds={lineBox.left-1,lineBox.top-1,lineBox.right+1,lineBox.bottom+1};
        const RECT frame={0,0,static_cast<LONG>(g_tracking.displayWidth),static_cast<LONG>(g_tracking.displayHeight)};
        if(!IntersectRect(&bounds,&bounds,&clip) || !IntersectRect(&bounds,&bounds,&frame))return false;
        const unsigned width=static_cast<unsigned>(bounds.right-bounds.left);
        const unsigned height=static_cast<unsigned>(bounds.bottom-bounds.top);
        const size_t area=static_cast<size_t>(width)*height;
        const size_t charge=NativeMaskCharge(width,height);
        if(!width || !height || width>8192 || height>8192 || area>1024*1024 || g_layerBytes+charge>64*1024*1024)return false;
        DWORD rgba=0;bool havePalette=false;
        for(const auto& existing:g_layers)
        {
            if(existing.unit && !existing.hasLineRgba)
            {
                rgba=existing.unit->palette[color];
                havePalette=true;
                break;
            }
        }
        if(!havePalette && g_lastFramePaletteValid){rgba=g_lastFramePalette[color];havePalette=true;}
        if(!havePalette)
        {
            DWORD palette[256];
            if(!ModelCapture::WorldPalette(palette))return false;
            memcpy(g_lastFramePalette,palette,sizeof(palette));
            g_lastFramePaletteValid=true;
            rgba=palette[color];
        }
        if(!g_candidateReady)
        {
            const unsigned cols=(g_tracking.displayWidth+LayerCellSize()-1)/LayerCellSize();
            const unsigned rows=(g_tracking.displayHeight+LayerCellSize()-1)/LayerCellSize();
            if(g_gridColumns!=cols || g_gridRows!=rows)
            {
                try
                {
                    g_gridColumns=cols;g_gridRows=rows;
                    g_layerGrid.assign(static_cast<size_t>(cols)*rows,{});
                }
                catch(...){g_gridColumns=g_gridRows=0;return false;}
            }
        }
        if(!g_gridColumns || !g_gridRows)return false;
        FlushStockNanoIfOverlaps(bounds);
        const unsigned index=static_cast<unsigned>(g_layers.size());
        Layer line;
        // Always enable analytic GPU anti-aliasing on whiteboard drawlines in HW mode
        // (zero extra GPU cost; keeps lines smooth regardless of Model AA or unit presence).
        const unsigned lineScale=(std::max)(2u,ModelOptions::Scale());
        const unsigned lineScaleY=(std::max)(2u,ModelOptions::ScaleY());
        line.unit=LineStyle(width,height,lineScale,lineScaleY);
        line.rect=bounds;line.counted=false;line.cpuSkipped=true;line.displayOnly=true;
        line.lineColor=color;line.lineRgba=rgba;line.hasLineRgba=true;
        line.lineX0=x0;line.lineY0=y0;line.lineX1=x1;line.lineY1=y1;
        if(PackedMasks())line.mask.SetRect(width,height,RECT{0,0,static_cast<LONG>(width),static_cast<LONG>(height)});
        else line.mask.assign(area,255);
        const LONG left=(std::max)(0L,bounds.left/LayerCellSize());
        const LONG right=(std::min)(static_cast<LONG>(g_gridColumns-1),(bounds.right-1)/LayerCellSize());
        const LONG top=(std::max)(0L,bounds.top/LayerCellSize());
        const LONG bottom=(std::min)(static_cast<LONG>(g_gridRows-1),(bounds.bottom-1)/LayerCellSize());
        g_layers.push_back(std::move(line));
        try
        {
            g_layerVisits.push_back(0);
            for(LONG gy=top;gy<=bottom;++gy)for(LONG gx=left;gx<=right;++gx)
                g_layerGrid[gy*g_gridColumns+gx].push_back(index);
        }
        catch(...)
        {
            for(LONG gy=top;gy<=bottom;++gy)for(LONG gx=left;gx<=right;++gx)
            {
                auto& cell=g_layerGrid[gy*g_gridColumns+gx];
                if(!cell.empty() && cell.back()==index)cell.pop_back();
            }
            if(g_layerVisits.size()>index)g_layerVisits.pop_back();
            g_layers.pop_back();
            return false;
        }
        g_layerBytes+=charge;
        if(!g_candidateReady)
        {
            static_cast<Layer&>(g_candidate)=g_layers.back();
            g_candidate.width=g_tracking.displayWidth;
            g_candidate.height=g_tracking.displayHeight;
            g_candidate.frame=g_tracking.placement.frame;
            g_candidate.displayEpoch=g_copiedEpoch;
            g_candidateReady=true;
            g_tracking.placement.valid=true;
            g_tracking.placement.rect=bounds;
        }
        else
        {
            g_tracking.placement.valid=true;
            UnionRect(&g_tracking.placement.rect,&g_tracking.placement.rect,&bounds);
        }
        IncludeLatestOwnership();
        MarkOmittedBase();
        return true;
    }
    void SetSoftwareRecovery(void(*recover)()){g_softwareRecovery=recover;}
    void SetSoftwareRegionRecovery(void(*recover)(const void*,const RECT&)){g_softwareRegionRecovery=recover;}
    bool CanReplaceCPU()
    {
        return TrackingActive() && !g_tracking.copied && !g_retainFrame && !g_currentCandidate &&
            InterlockedCompareExchange(&g_backendGood,0,0) && !InterlockedCompareExchange(&g_forceCPU,0,0) &&
            InterlockedCompareExchange(&g_sceneHardware,0,0) && InterlockedCompareExchange(&g_allUnits,0,0);
    }
    bool OmitRetainedFrameModel()
    {
        if(!TrackingActive() || !g_retainFrame || g_tracking.copied || !InterlockedCompareExchange(&g_sceneHardware,0,0) ||
            !InterlockedCompareExchange(&g_backendGood,0,0) || InterlockedCompareExchange(&g_forceCPU,0,0))return false;
        AcquireSRWLockShared(&g_mailboxLock);bool complete=g_worldFrame && GetTickCount()-g_worldAt<100;ReleaseSRWLockShared(&g_mailboxLock);
        if(!complete)return false;
        MarkOmittedBase();
        static unsigned skipped=0;if(++skipped<=3 || skipped%10000==0)Log("RETAIN-CPU skippedRoots=%u frame=%u bodyLivePiecesAndShadows=omitted previousCompleteNativeFrame=retained",skipped,g_tracking.placement.frame);
        return true;
    }
    bool OmitRetainedWorldSprite(const void* pixels,int pitch)
    {
        // Never skip GAF draws after FrameLocked (g_tracking.display != nullptr):
        // TA draws left-sidebar HUD and UI elements between LOCK and COPY.
        if(!TrackingActive() || !g_retainFrame || g_tracking.copied || g_tracking.display || !InterlockedCompareExchange(&g_sceneHardware,0,0) ||
            !InterlockedCompareExchange(&g_backendGood,0,0) || InterlockedCompareExchange(&g_forceCPU,0,0) || pitch!=g_tracking.pitch)return false;
        uintptr_t base=reinterpret_cast<uintptr_t>(g_tracking.pixels),target=reinterpret_cast<uintptr_t>(pixels);
        if(!base || !pixels || target<base || target-base>=static_cast<size_t>(pitch)*g_tracking.canvasHeight)return false;
        AcquireSRWLockShared(&g_mailboxLock);bool complete=g_worldFrame && GetTickCount()-g_worldAt<100;ReleaseSRWLockShared(&g_mailboxLock);
        if(!complete)return false;MarkOmittedBase();
        g_fastRectGate.threadId=g_trackingThread;
        g_fastRectGate.pixels=reinterpret_cast<uintptr_t>(g_tracking.pixels);
        g_fastRectGate.surfaceBytes=static_cast<DWORD>(static_cast<size_t>(g_tracking.pitch)*g_tracking.canvasHeight);
        g_fastRectGate.pitch=g_tracking.pitch;
        g_fastRectGate.retainGafActive=1;
        static unsigned skipped=0;if(++skipped<=3 || skipped%10000==0)Log("RETAIN-SPRITE skipped=%u frame=%u cpuDraw=omitted previousCompleteNativeFrame=retained",skipped,g_tracking.placement.frame);
        return true;
    }
    bool AdmitReplacement(Unit&& unit,const void* pixels,unsigned width,unsigned height,int pitch,const RECT& clip,int x,int y)
    {
        FlushStockNano();
        if(!CanReplaceCPU() || pixels!=g_tracking.pixels || pitch!=g_tracking.pitch || width!=g_tracking.placement.width || height!=g_tracking.placement.height)return false;
        unit.sourceWidth=unit.width;unit.sourceHeight=unit.height;unit.sourceHotX=unit.hotX;unit.sourceHotY=unit.hotY;
        unsigned w=unit.width,h=unit.height;int hx=unit.hotX,hy=unit.hotY;BYTE key=unit.key;
        RECT full={x-hx,y-hy,x-hx+static_cast<LONG>(w),y-hy+static_cast<LONG>(h)},bounds={clip.left,clip.top,clip.right+1,clip.bottom+1};
        if(ModernEffectCapture())
        {
            if(!Valid(unit))return false;
            if(!HasLayerRoom() || g_layerBytes+NativeMaskCharge(w,h)>64*1024*1024){Refused("native-layer-budget");return false;}
            if(g_selected!=g_subjectIdentity || (unit.identityToken && unit.identityToken!=reinterpret_cast<uintptr_t>(g_subjectIdentity))){Refused("packet-identity");return false;}
            RECT frame={0,0,static_cast<LONG>(width),static_cast<LONG>(height)},visible={};
            if(!IntersectRect(&visible,&full,&bounds) || !IntersectRect(&visible,&visible,&frame))return false;
            try
            {
                static unsigned long long nextDirectSerial=1ull<<62;
                WorldFrame next;
                next.identity=g_selected;next.width=width;next.height=height;
                next.displayEpoch=g_composingEpoch;next.frame=g_tracking.placement.frame;
                next.rect=full;next.unit=std::make_shared<const Unit>(std::move(unit));
                next.serial=++nextDirectSerial;next.cpuSkipped=true;
                RECT local=visible;OffsetRect(&local,-full.left,-full.top);
                next.mask.SetRect(w,h,local);
                g_readyFrame=g_tracking.placement.frame;
                g_subjectBlits=1;
                g_candidate=std::move(next);g_currentCandidate=true;g_candidateReady=true;
                g_fastRectGate.active=0;g_fastRectGate.gafFastActive=0;
            }
            catch(...){g_currentCandidate=false;g_candidateReady=!g_layers.empty();g_subjectBlits=0;SyncFastRectGate();return false;}
        }
        else
        {
            if(!Publish(std::move(unit)))return false;
            g_subjectBlits=1;CandidateBlit(full,bounds,w,h,true,hx,hy,key,true);
            if(g_currentCandidate){g_fastRectGate.active=0;g_fastRectGate.gafFastActive=0;}
            if(!g_currentCandidate){g_subjectBlits=0;return false;}
            g_candidate.cpuSkipped=true;
        }
        MarkOmittedBase();
        if(g_visibleSubjects.insert(g_subjectIdentity).second)++g_tracking.subjects;
        g_tracking.placement.valid=true;UnionRect(&g_tracking.placement.rect,&g_tracking.placement.rect,&g_candidate.rect);++g_tracking.placement.blits;
        auto own=[&](auto&& self,const Unit& value)->void{if(value.identityToken){g_ownedSubjects.insert(value.identityToken);g_replacedSubjects.insert(value.identityToken);}for(const auto& child:value.attached)self(self,*child.unit);};own(own,*g_candidate.unit);
        return true;
    }
    bool ReplacedPiece()
    {
        return OwnDirectPiece() && g_pieceReplaced;
    }
#include "RecoveryCopySpans.inl"
    bool ReplaySoftware(const void* identity,SoftwareDraw draw,void* context,bool force,const RECT* region)
    {
        if(!TrackingActive())return false;
        Layer* layer=nullptr;
        if(g_currentCandidate && g_candidate.identity==identity && (g_candidate.cpuSkipped || force))layer=&g_candidate;
        auto found=g_replayLayers.find(identity);
        if(
#ifdef TADR_MODEL_TEST
            !g_testR20Submission &&
#endif
            found!=g_replayLayers.end() && found->second<g_layers.size() && g_layers[found->second].identity==identity && g_layers[found->second].draw && (g_layers[found->second].cpuSkipped || force))layer=&g_layers[found->second];
        else for(auto& candidate:g_layers)if(candidate.identity==identity && (candidate.cpuSkipped || force) && candidate.draw)layer=&candidate;
        if(!layer)return true;
        TraceRecovery(*layer,region,false);RecoveryTimer recoveryTimer;
        unsigned width=g_tracking.canvasWidth,height=g_tracking.canvasHeight;
        int tx=g_tracking.copied?g_tracking.copyX:0,ty=g_tracking.copied?g_tracking.copyY:0;
        RECT visible=layer->rect,frame={tx,ty,tx+static_cast<LONG>(width),ty+static_cast<LONG>(height)};
        if(!IntersectRect(&visible,&visible,&frame) || (region && !IntersectRect(&visible,&visible,region)))return true;
#ifdef TADR_MODEL_TEST
        if(!g_testR21Mode)
#endif
        if(!RemainingOwnership(*layer,visible)){if(!region){layer->cpuSkipped=false;for(auto& previous:g_layers)if(previous.identity==identity)previous.cpuSkipped=false;}return true;}
        if(layer->softwareMask.empty())
        {
            ++g_recoveryCaches;
            size_t area=static_cast<size_t>(layer->unit->width)*layer->unit->height;
            if(g_layerBytes+area*2>128*1024*1024)return false;
            // Uncloaked model body blits are keyed/opaque. Render into the same
            // key as their GAF, so cached software coverage never erases another
            // model or a later effect through a transparent part of this one.
            layer->softwarePixels.assign(area,layer->unit->key);layer->softwareMask.assign(area,0);g_layerBytes+=area*2;
            unsigned columns=(layer->unit->width+15)/16,rows=(layer->unit->height+15)/16;layer->softwareTiles.assign(static_cast<size_t>(columns)*rows,0);layer->recoveryTiles=0;
            if(draw)
            {
                // Legacy callback remains available to the ABI harness.
                size_t bytes=static_cast<size_t>(g_tracking.pitch)*height;std::vector<BYTE> scratch(bytes,layer->unit->key);
                if(!draw(context,scratch.data(),g_tracking.pitch)){layer->softwarePixels.clear();layer->softwareMask.clear();layer->softwareTiles.clear();return false;}
                for(unsigned row=0;row<layer->unit->height;++row)for(unsigned col=0;col<layer->unit->width;++col)
                {
                    int sx=layer->rect.left+col-tx,sy=layer->rect.top+row-ty;
                    if(sx<0 || sy<0 || sx>=static_cast<int>(width) || sy>=static_cast<int>(height))continue;
                    size_t at=static_cast<size_t>(row)*layer->unit->width+col;BYTE value=scratch[static_cast<size_t>(sy)*g_tracking.pitch+sx];
                    layer->softwarePixels[at]=value;if(value!=layer->unit->key)layer->softwareMask[at]=255;
                }
                std::fill(layer->softwareTiles.begin(),layer->softwareTiles.end(),BYTE(1));
            }
        }
        if(!draw)
        {
            const Unit& u=*layer->unit;unsigned columns=(u.width+15)/16;
            RECT local=visible;OffsetRect(&local,-layer->rect.left,-layer->rect.top);
            RECT canvas={tx-layer->rect.left,ty-layer->rect.top,tx+static_cast<LONG>(width)-layer->rect.left,ty+static_cast<LONG>(height)-layer->rect.top};
            auto raster=[&](const RECT& clip)->bool
            {
                std::vector<float> depth(static_cast<size_t>(clip.right-clip.left)*(clip.bottom-clip.top),-1e30f);
                auto recover=[&](auto&& self,const Unit& value,UnitPose::Vec3 origin,unsigned nesting)->bool
                {
                    if(nesting>=16 || !value.skinned || !GpuModels::RecoverIndexed(*value.skinned,u.width,u.height,u.hotX,u.hotY,u.key,value.heightBias,value.Shade(),layer->softwarePixels,depth,clip,origin,GeometryForRecovery(*layer),&g_recoveryGeometryRemaining,nesting>0))return false;
                    for(const auto& child:value.attached){auto offset=origin;offset.x+=child.offset.x;offset.y+=child.offset.y;offset.z+=child.offset.z;if(!child.unit || !self(self,*child.unit,offset,nesting+1))return false;}
                    return true;
                };
                if(!recover(recover,u,{},0))return false;
                for(LONG y=clip.top;y<clip.bottom;++y)for(LONG x=clip.left;x<clip.right;++x){size_t at=static_cast<size_t>(y)*u.width+x;if(layer->softwarePixels[at]!=u.key)layer->softwareMask[at]=255;}return true;
            };
#ifdef TADR_MODEL_TEST
            if(g_testR20Submission)
            {
                if(std::find(layer->softwareTiles.begin(),layer->softwareTiles.end(),BYTE(0))!=layer->softwareTiles.end())
                {
                    RECT clip={0,0,static_cast<LONG>(u.width),static_cast<LONG>(u.height)};
                    if(IntersectRect(&clip,&clip,&canvas) && !raster(clip))return false;
                    std::fill(layer->softwareTiles.begin(),layer->softwareTiles.end(),BYTE(1));
                }
            }
            else
#endif
            {
                unsigned missing=0;for(LONG y=local.top/16;y<=(local.bottom-1)/16;++y)for(LONG x=local.left/16;x<=(local.right-1)/16;++x)if(!layer->softwareTiles[static_cast<size_t>(y)*columns+x])++missing;
                RECT full={0,0,static_cast<LONG>(u.width),static_cast<LONG>(u.height)};IntersectRect(&full,&full,&canvas);
                size_t fullTiles=static_cast<size_t>((full.right-full.left+15)/16)*((full.bottom-full.top+15)/16);
                // Tiny effect spans should not raster a whole 64-square body
                // tile. Broad/dispersed requests promote to one complete cache
                // before repeated bone transforms become more expensive.
                // Indexed geometry makes small requests cheap. Do not promote
                // them to a full model after only 1/32 of its tiles. Keep that
                // earlier policy when no bounded spatial index is available.
                bool spatial=TightSpriteOwnership() && GpuModels::SpatialRecoveryReady(layer->recoveryGeometry.get());
                if(missing && layer->recoveryTiles+missing>(std::max)(size_t(2),fullTiles/(spatial?2:32)))
                {
                    if(!raster(full))return false;std::fill(layer->softwareTiles.begin(),layer->softwareTiles.end(),BYTE(1));layer->recoveryTiles=static_cast<unsigned>(fullTiles);
                }
                else for(LONG tileY=local.top/16;tileY<=(local.bottom-1)/16;++tileY)for(LONG tileX=local.left/16;tileX<=(local.right-1)/16;++tileX)
                {
                    size_t tile=static_cast<size_t>(tileY)*columns+tileX;if(layer->softwareTiles[tile])continue;
                    RECT clip={tileX*16,tileY*16,(std::min)((tileX+1)*16,static_cast<LONG>(u.width)),(std::min)((tileY+1)*16,static_cast<LONG>(u.height))};
                    if(!IntersectRect(&clip,&clip,&canvas))continue;
                    if(!raster(clip)){layer->softwarePixels.clear();layer->softwareMask.clear();layer->softwareTiles.clear();return false;}layer->softwareTiles[tile]=1;++layer->recoveryTiles;
                }
            }
        }
        g_recoveryPixels+=static_cast<unsigned long long>(visible.right-visible.left)*(visible.bottom-visible.top);
        // Effects can recover one scanline at a time. Iterate only that span,
        // rather than revisiting a multi-megapixel canvas for every scanline.
        if(!CopyRecoveredSpans(*layer,visible))
        for(int row=visible.top-layer->rect.top;row<visible.bottom-layer->rect.top;++row)
            for(int col=visible.left-layer->rect.left;col<visible.right-layer->rect.left;++col)
            {
#ifdef TADR_MODEL_TEST
                ++g_testRecoveryVisits;
#endif
                size_t at=static_cast<size_t>(row)*layer->unit->width+col;
                if(!static_cast<const OwnershipMask&>(layer->mask)[at] || !layer->softwareMask[at])continue;
                int dx=layer->rect.left+col,dy=layer->rect.top+row,sx=dx-tx,sy=dy-ty;
                if(sx<0 || sy<0 || sx>=static_cast<int>(width) || sy>=static_cast<int>(height))continue;
                BYTE value=layer->softwarePixels[at];
                if(layer->unit->opacity<1 && layer->unit->blend)
                {
                    BYTE destination=static_cast<const BYTE*>(g_tracking.pixels)[static_cast<size_t>(sy)*g_tracking.pitch+sx];
                    value=(*layer->unit->blend)[static_cast<unsigned>(value)*256+destination];
                }
                const_cast<BYTE*>(static_cast<const BYTE*>(g_tracking.pixels))[static_cast<size_t>(sy)*g_tracking.pitch+sx]=value;
                if(g_tracking.copied && dx>=0 && dy>=0 && dx<static_cast<int>(g_tracking.displayWidth) && dy<static_cast<int>(g_tracking.displayHeight))
                    const_cast<BYTE*>(static_cast<const BYTE*>(g_tracking.display))[static_cast<size_t>(dy)*g_tracking.displayPitch+dx]=value;
            }
        if(!region){layer->cpuSkipped=false;for(auto& previous:g_layers)if(previous.identity==identity)previous.cpuSkipped=false;}return true;
    }
    void RestoreSprite(const Layer& layer,const RECT* region)
    {
        if(!layer.sprite || !layer.unit)return;
        int tx=g_tracking.copied?g_tracking.copyX:0,ty=g_tracking.copied?g_tracking.copyY:0;
        RECT visible=layer.rect,frame={tx,ty,tx+static_cast<LONG>(g_tracking.canvasWidth),ty+static_cast<LONG>(g_tracking.canvasHeight)};
        if(!IntersectRect(&visible,&visible,&frame) || (region && !IntersectRect(&visible,&visible,region)))return;
        const Sprite& sprite=*layer.sprite;
        if(!PrepareSpritePixels(sprite))throw 1;
#ifdef TADR_MODEL_TEST
        if(!g_testR21Mode)
#endif
        {RECT occupied=sprite.visible;OffsetRect(&occupied,layer.rect.left,layer.rect.top);if(!IntersectRect(&visible,&visible,&occupied))return;}
#ifdef TADR_MODEL_TEST
        if(!g_testScalarSpriteRecovery && !g_testR21Mode)
#endif
        if(sprite.width==layer.unit->width && sprite.height==layer.unit->height &&
            CopyRecoveryRows(layer,visible,sprite.pixels,nullptr,sprite.key,layer.spriteMode==2))return;
        for(LONG y=visible.top;y<visible.bottom;++y)for(LONG x=visible.left;x<visible.right;++x)
        {
            size_t at=static_cast<size_t>(y-layer.rect.top)*sprite.width+x-layer.rect.left;
            if(!layer.mask[at] || sprite.pixels[at]==sprite.key)continue;
            size_t destination=static_cast<size_t>(y-ty)*g_tracking.pitch+x-tx;BYTE value=sprite.pixels[at];
            if(layer.spriteMode==2 && layer.unit->blend)value=(*layer.unit->blend)[static_cast<unsigned>(value-79)*256+static_cast<const BYTE*>(g_tracking.pixels)[destination]];
            else if(layer.unit->opacity<1 && layer.unit->blend)value=(*layer.unit->blend)[static_cast<unsigned>(value)*256+static_cast<const BYTE*>(g_tracking.pixels)[destination]];
            const_cast<BYTE*>(static_cast<const BYTE*>(g_tracking.pixels))[destination]=value;
            if(g_tracking.copied && x>=0 && y>=0 && x<static_cast<LONG>(g_tracking.displayWidth) && y<static_cast<LONG>(g_tracking.displayHeight))
                const_cast<BYTE*>(static_cast<const BYTE*>(g_tracking.display))[static_cast<size_t>(y)*g_tracking.displayPitch+x]=value;
        }
    }
    void RestoreOverlay(const Layer& layer,const RECT* region=nullptr)
    {
        if(!layer.sprite && !layer.effect && !layer.preview && layer.nano<0 && layer.lineColor<0 && layer.gpuPolyColor<0 && !layer.gpuTexturedQuad && !layer.gpuGrayRect && !layer.gpuGraySprite)return;
        TraceRecovery(layer,region,true);
        struct Timer {LARGE_INTEGER start;Timer(){QueryPerformanceCounter(&start);}~Timer(){g_overlayRecoveryMs+=Since(start);}} timer;
#ifdef TADR_MODEL_TEST
        if(!g_testR21Mode)
#endif
        {RECT visible=layer.rect;if((region && !IntersectRect(&visible,&visible,region)) || !RemainingOwnership(layer,visible))return;}
        if(layer.gpuGrayRect || layer.gpuGraySprite)
        {
            int tx=g_tracking.copied?g_tracking.copyX:0,ty=g_tracking.copied?g_tracking.copyY:0;
            RECT visible=layer.rect,frame={tx,ty,tx+static_cast<LONG>(g_tracking.canvasWidth),ty+static_cast<LONG>(g_tracking.canvasHeight)};
            if(!IntersectRect(&visible,&visible,&frame) || (region && !IntersectRect(&visible,&visible,region)))return;
            const Sprite* sp=layer.gpuGraySprite?layer.sprite.get():nullptr;
            if(layer.fogDither)
            {
                const int parity=static_cast<int>(layer.fogDither-1);
                for(LONG py=visible.top;py<visible.bottom;++py)
                {
                    const LONG ly=py-layer.rect.top;
                    BYTE* dstRow=const_cast<BYTE*>(static_cast<const BYTE*>(g_tracking.pixels))+static_cast<size_t>(py-ty)*g_tracking.pitch;
                    BYTE* dispRow=(g_tracking.copied && py>=0 && py<static_cast<LONG>(g_tracking.displayHeight))
                        ? const_cast<BYTE*>(static_cast<const BYTE*>(g_tracking.display))+static_cast<size_t>(py)*g_tracking.displayPitch : nullptr;
                    for(LONG px=visible.left;px<visible.right;++px)
                    {
                        if(((px+py+parity)&1)!=0)continue;
                        const size_t at=static_cast<size_t>(ly)*layer.unit->width+static_cast<size_t>(px-layer.rect.left);
                        if(!layer.mask[at])continue;
                        if(sp && sp->pixels[at]==sp->key)continue;
                        dstRow[px-tx]=0;
                        if(dispRow && px>=0 && px<static_cast<LONG>(g_tracking.displayWidth))dispRow[px]=0;
                    }
                }
                return;
            }
            if(!layer.grayTable)return;
            const BYTE* table=layer.grayTable->data();
            for(LONG py=visible.top;py<visible.bottom;++py)
            {
                const LONG ly=py-layer.rect.top;
                BYTE* dstRow=const_cast<BYTE*>(static_cast<const BYTE*>(g_tracking.pixels))+static_cast<size_t>(py-ty)*g_tracking.pitch;
                BYTE* dispRow=(g_tracking.copied && py>=0 && py<static_cast<LONG>(g_tracking.displayHeight))
                    ? const_cast<BYTE*>(static_cast<const BYTE*>(g_tracking.display))+static_cast<size_t>(py)*g_tracking.displayPitch : nullptr;
                for(LONG px=visible.left;px<visible.right;++px)
                {
                    const size_t at=static_cast<size_t>(ly)*layer.unit->width+static_cast<size_t>(px-layer.rect.left);
                    if(!layer.mask[at])continue;
                    if(sp && sp->pixels[at]==sp->key)continue;
                    const BYTE v=table[dstRow[px-tx]];
                    dstRow[px-tx]=v;
                    if(dispRow && px>=0 && px<static_cast<LONG>(g_tracking.displayWidth))dispRow[px]=v;
                }
            }
            return;
        }
        if(layer.gpuPolyColor>=0)
        {
            int tx=g_tracking.copied?g_tracking.copyX:0,ty=g_tracking.copied?g_tracking.copyY:0;
            RECT visible=layer.rect,frame={tx,ty,tx+static_cast<LONG>(g_tracking.canvasWidth),ty+static_cast<LONG>(g_tracking.canvasHeight)};
            if(!IntersectRect(&visible,&visible,&frame) || (region && !IntersectRect(&visible,&visible,region)))return;
            const float x0=layer.gpuQuadXY[0],y0=layer.gpuQuadXY[1],x1=layer.gpuQuadXY[2],y1=layer.gpuQuadXY[3],x2=layer.gpuQuadXY[4],y2=layer.gpuQuadXY[5];
            const float area=(x1-x0)*(y2-y0)-(y1-y0)*(x2-x0);
            if(area<=0.f)return;
            const BYTE value=static_cast<BYTE>(layer.gpuPolyColor);
            for(LONG py=visible.top;py<visible.bottom;++py)
            {
                const float fy=static_cast<float>(py)+0.5f;
                for(LONG px=visible.left;px<visible.right;++px)
                {
                    const float fx=static_cast<float>(px)+0.5f;
                    if((x1-x0)*(fy-y0)-(y1-y0)*(fx-x0)<0.f)continue;
                    if((x2-x1)*(fy-y1)-(y2-y1)*(fx-x1)<0.f)continue;
                    if((x0-x2)*(fy-y2)-(y0-y2)*(fx-x2)<0.f)continue;
                    const size_t at=static_cast<size_t>(py-layer.rect.top)*layer.unit->width+static_cast<size_t>(px-layer.rect.left);
                    if(!layer.mask[at])continue;
                    const_cast<BYTE*>(static_cast<const BYTE*>(g_tracking.pixels))[static_cast<size_t>(py-ty)*g_tracking.pitch+(px-tx)]=value;
                    if(g_tracking.copied && px>=0 && py>=0 && px<static_cast<LONG>(g_tracking.displayWidth) && py<static_cast<LONG>(g_tracking.displayHeight))
                        const_cast<BYTE*>(static_cast<const BYTE*>(g_tracking.display))[static_cast<size_t>(py)*g_tracking.displayPitch+px]=value;
                }
            }
            return;
        }
        if(layer.gpuTexturedQuad && layer.sprite)
        {
            int tx=g_tracking.copied?g_tracking.copyX:0,ty=g_tracking.copied?g_tracking.copyY:0;
            RECT visible=layer.rect,frame={tx,ty,tx+static_cast<LONG>(g_tracking.canvasWidth),ty+static_cast<LONG>(g_tracking.canvasHeight)};
            if(!IntersectRect(&visible,&visible,&frame) || (region && !IntersectRect(&visible,&visible,region)))return;
            const Sprite& sp=*layer.sprite;
            if(sp.pixels.size()!=size_t(sp.width)*sp.height)return;
            static const int tris[2][3]={{0,1,2},{0,2,3}};
            for(int t=0;t<2;++t)
            {
                const int i0=tris[t][0],i1=tris[t][1],i2=tris[t][2];
                const float x0=layer.gpuQuadXY[i0*2],y0=layer.gpuQuadXY[i0*2+1];
                const float x1=layer.gpuQuadXY[i1*2],y1=layer.gpuQuadXY[i1*2+1];
                const float x2=layer.gpuQuadXY[i2*2],y2=layer.gpuQuadXY[i2*2+1];
                const float denom=(x1-x0)*(y2-y0)-(y1-y0)*(x2-x0);
                if(denom<=0.f)continue;
                const float inv=1.f/denom;
                const float u0=layer.gpuQuadUV[i0*2],v0=layer.gpuQuadUV[i0*2+1];
                const float u1=layer.gpuQuadUV[i1*2],v1=layer.gpuQuadUV[i1*2+1];
                const float u2=layer.gpuQuadUV[i2*2],v2=layer.gpuQuadUV[i2*2+1];
                for(LONG py=visible.top;py<visible.bottom;++py)
                {
                    const float fy=static_cast<float>(py)+0.5f;
                    for(LONG px=visible.left;px<visible.right;++px)
                    {
                        const float fx=static_cast<float>(px)+0.5f;
                        const float w1=((fx-x0)*(y2-y0)-(fy-y0)*(x2-x0))*inv;
                        const float w2=((x1-x0)*(fy-y0)-(y1-y0)*(fx-x0))*inv;
                        const float w0=1.f-w1-w2;
                        if(w0<0.f || w1<0.f || w2<0.f)continue;
                        const size_t at=static_cast<size_t>(py-layer.rect.top)*layer.unit->width+static_cast<size_t>(px-layer.rect.left);
                        if(!layer.mask[at])continue;
                        int tu=static_cast<int>(std::floor(w0*u0+w1*u1+w2*u2+0.5f));
                        int tv=static_cast<int>(std::floor(w0*v0+w1*v1+w2*v2+0.5f));
                        tu=(std::max)(0,(std::min)(tu,static_cast<int>(sp.width)-1));
                        tv=(std::max)(0,(std::min)(tv,static_cast<int>(sp.height)-1));
                        const BYTE value=sp.pixels[static_cast<size_t>(tv)*sp.width+static_cast<size_t>(tu)];
                        const_cast<BYTE*>(static_cast<const BYTE*>(g_tracking.pixels))[static_cast<size_t>(py-ty)*g_tracking.pitch+(px-tx)]=value;
                        if(g_tracking.copied && px>=0 && py>=0 && px<static_cast<LONG>(g_tracking.displayWidth) && py<static_cast<LONG>(g_tracking.displayHeight))
                            const_cast<BYTE*>(static_cast<const BYTE*>(g_tracking.display))[static_cast<size_t>(py)*g_tracking.displayPitch+px]=value;
                    }
                }
            }
            return;
        }
        if(layer.sprite){RestoreSprite(layer,region);return;}
        if(layer.effect)
        {
            size_t area=static_cast<size_t>(layer.unit->width)*layer.unit->height;
            RECT local={0,0,static_cast<LONG>(layer.unit->width),static_cast<LONG>(layer.unit->height)};
            if(region){local=*region;OffsetRect(&local,-layer.rect.left,-layer.rect.top);RECT full={0,0,static_cast<LONG>(layer.unit->width),static_cast<LONG>(layer.unit->height)};if(!IntersectRect(&local,&local,&full))return;}
            if(layer.softwareMask.empty())
            {
                if(g_layerBytes+area*2>128*1024*1024)throw 1;layer.softwareMask.assign(area,0);g_layerBytes+=area*2;
                unsigned columns=(layer.unit->width+63)/64,rows=(layer.unit->height+63)/64;layer.softwareTiles.assign(static_cast<size_t>(columns)*rows,0);
            }
#ifdef TADR_MODEL_TEST
            if(g_testLegacyEffectRecovery)
            {
                if(!GpuModels::RecoverEffect(*layer.unit->skinned,layer.unit->width,layer.unit->height,layer.unit->hotX,layer.unit->hotY,layer.unit->key,layer.softwarePixels,&local,nullptr,nullptr,layer.unit->heightBias))throw 1;
                for(LONG row=local.top;row<local.bottom;++row)for(LONG col=local.left;col<local.right;++col){size_t at=static_cast<size_t>(row)*layer.unit->width+col;layer.softwareMask[at]=layer.softwarePixels[at]==layer.unit->key?0:255;}
            }
            else
#endif
            {
            // Each immutable effect layer can be requested many times by stock
            // scanlines. Rasterize a source tile once, then reuse its indices.
            unsigned columns=(layer.unit->width+63)/64;
            for(LONG ty=local.top/64;ty<=(local.bottom-1)/64;++ty)for(LONG tx=local.left/64;tx<=(local.right-1)/64;++tx)
            {
                size_t tile=static_cast<size_t>(ty)*columns+tx;if(layer.softwareTiles[tile]){++g_effectTileHits;continue;}
                RECT raster={tx*64,ty*64,(std::min)((tx+1)*64,static_cast<LONG>(layer.unit->width)),(std::min)((ty+1)*64,static_cast<LONG>(layer.unit->height))};
                if(!GpuModels::RecoverEffect(*layer.unit->skinned,layer.unit->width,layer.unit->height,layer.unit->hotX,layer.unit->hotY,layer.unit->key,layer.softwarePixels,&raster,GeometryForRecovery(layer),&g_recoveryGeometryRemaining,layer.unit->heightBias))throw 1;
                for(LONG row=raster.top;row<raster.bottom;++row)for(LONG col=raster.left;col<raster.right;++col){size_t at=static_cast<size_t>(row)*layer.unit->width+col;layer.softwareMask[at]=layer.softwarePixels[at]==layer.unit->key?0:255;}
                layer.softwareTiles[tile]=1;++g_effectRasterizations;
            }
            }
        }
        int tx=g_tracking.copied?g_tracking.copyX:0,ty=g_tracking.copied?g_tracking.copyY:0;
        RECT visible=layer.rect;
        if(region && !IntersectRect(&visible,&visible,region))return;
        if(layer.lineColor>=0 && layer.softwareMask.empty())
        {
            const BYTE value=static_cast<BYTE>(layer.lineColor);
            int x=layer.lineX0,y=layer.lineY0,x1=layer.lineX1,y1=layer.lineY1;
            int dx=abs(x1-x),sx=x<x1?1:-1,dy=-abs(y1-y),sy=y<y1?1:-1,error=dx+dy;
            for(;;)
            {
                if(x>=visible.left && x<visible.right && y>=visible.top && y<visible.bottom)
                {
                    size_t at=static_cast<size_t>(y-layer.rect.top)*layer.unit->width+static_cast<size_t>(x-layer.rect.left);
                    if(layer.mask[at])
                    {
                        if(!layer.displayOnly)
                        {
                            int sxPos=x-tx,syPos=y-ty;
                            if(sxPos>=0 && syPos>=0 && sxPos<static_cast<int>(g_tracking.canvasWidth) && syPos<static_cast<int>(g_tracking.canvasHeight))
                                const_cast<BYTE*>(static_cast<const BYTE*>(g_tracking.pixels))[static_cast<size_t>(syPos)*g_tracking.pitch+sxPos]=value;
                        }
                        if(g_tracking.copied && x>=0 && y>=0 && x<static_cast<int>(g_tracking.displayWidth) && y<static_cast<int>(g_tracking.displayHeight))
                            const_cast<BYTE*>(static_cast<const BYTE*>(g_tracking.display))[static_cast<size_t>(y)*g_tracking.displayPitch+x]=value;
                    }
                }
                if(x==x1 && y==y1)break;
                int twice=error*2;if(twice>=dy){error+=dy;x+=sx;}if(twice<=dx){error+=dx;y+=sy;}
            }
            return;
        }
        if(layer.effect && layer.nano<0 && CopyRecoveredSpans(layer,visible))return;
        for(int row=visible.top-layer.rect.top;row<visible.bottom-layer.rect.top;++row)
            for(int col=visible.left-layer.rect.left;col<visible.right-layer.rect.left;++col)
        {
                size_t at=static_cast<size_t>(row)*layer.unit->width+col;
                if(!layer.mask[at] || (layer.nano<0 && !layer.softwareMask[at]))continue;
                int dx=layer.rect.left+col,dy=layer.rect.top+row,sx=dx-tx,sy=dy-ty;
                BYTE value=layer.nano<0 || !layer.nanoPoints.empty()?layer.softwarePixels[at]:static_cast<BYTE>(layer.nano);
                if(layer.effect && layer.unit->opacity<1 && layer.unit->blend && sx>=0 && sy>=0 && sx<static_cast<int>(g_tracking.canvasWidth) && sy<static_cast<int>(g_tracking.canvasHeight))
                {BYTE below=static_cast<const BYTE*>(g_tracking.pixels)[static_cast<size_t>(sy)*g_tracking.pitch+sx];value=(*layer.unit->blend)[static_cast<unsigned>(value)*256+below];}
                if(sx>=0 && sy>=0 && sx<static_cast<int>(g_tracking.canvasWidth) && sy<static_cast<int>(g_tracking.canvasHeight))
                    const_cast<BYTE*>(static_cast<const BYTE*>(g_tracking.pixels))[static_cast<size_t>(sy)*g_tracking.pitch+sx]=value;
                if(g_tracking.copied && dx>=0 && dy>=0 && dx<static_cast<int>(g_tracking.displayWidth) && dy<static_cast<int>(g_tracking.displayHeight))
                    const_cast<BYTE*>(static_cast<const BYTE*>(g_tracking.display))[static_cast<size_t>(dy)*g_tracking.displayPitch+dx]=value;
        }
    }
    void RestoreSoftwareOverlays(){for(const auto& layer:g_layers)RestoreOverlay(layer);}
    void RecoverSoftwareLayers()
    {
        FlushStockNano();
        if(!g_softwareRegionRecovery)return;
        bool needed=false;
        auto recover=[&](Layer& layer)
        {
            if(!layer.draw){layer.cpuSkipped=false;return;}
            needed=needed || layer.cpuSkipped;if(!needed)return;
            if(layer.nano>=0 || layer.preview || layer.sprite || layer.effect || layer.lineColor>=0 || layer.gpuPolyColor>=0 || layer.gpuTexturedQuad || layer.gpuGrayRect || layer.gpuGraySprite){RestoreOverlay(layer);layer.cpuSkipped=false;}
            else if(layer.counted){g_softwareRegionRecovery(layer.identity,layer.rect);layer.cpuSkipped=false;}
        };
        for(auto& layer:g_layers)recover(layer);
        if(g_currentCandidate)recover(g_candidate);
        g_replacedSubjects.clear();
    }
    unsigned ReplacedCount(){return static_cast<unsigned>(InterlockedCompareExchange(&g_replacedCount,0,0));}
    void BeginDirectPiece(const void* identity,const void* pixels,int pitch)
    {
        FlushStockNano();
        if(g_pieceDepth<16){g_pieceStack[g_pieceDepth]=g_pieceOwned;g_pieceReplacedStack[g_pieceDepth++]=g_pieceReplaced;}else {++g_pieceDepth;g_pieceOwned=false;g_pieceReplaced=false;return;}
        g_pieceOwned=false;g_pieceReplaced=false;if(!TracksPixels(pixels,pitch) || g_tracking.copied)return;
        g_pieceReplaced=g_replacedSubjects.count(reinterpret_cast<uintptr_t>(identity))!=0;
        if(g_ownedSubjects.count(reinterpret_cast<uintptr_t>(identity))){g_pieceOwned=true;g_fastRectGate.active=0;g_fastRectGate.gafFastActive=0;return;}
        if(g_currentCandidate && g_candidate.unit && g_candidate.unit->skinned)
        {
            auto owns=[&](auto&& self,const Unit& u)->bool{if(u.identityToken==reinterpret_cast<uintptr_t>(identity))return true;for(const auto& c:u.attached)if(self(self,*c.unit))return true;return false;};
            g_pieceOwned=g_candidate.identity==identity || owns(owns,*g_candidate.unit);
            if(g_pieceOwned){g_fastRectGate.active=0;g_fastRectGate.gafFastActive=0;}
        }
    }
    void EndDirectPiece(){if(g_pieceDepth>16){--g_pieceDepth;return;}if(g_pieceDepth){--g_pieceDepth;g_pieceOwned=g_pieceStack[g_pieceDepth];g_pieceReplaced=g_pieceReplacedStack[g_pieceDepth];}else g_pieceOwned=g_pieceReplaced=false;SyncFastRectGate();}
    bool HasCandidate(){return g_candidateReady && TrackingActive();}
    void RejectCandidate(const char* reason)
    {
        FlushStockNano();
        RecoverSoftware();
        // Old recovery indices refer to layers discarded by this fallback.
        // Their restored pixels are now in the CPU base; retain only new-layer
        // operations in a later owned diagnostic snapshot.
        g_recoveryOps.clear();
        if(HasCandidate())
        {
            Refused(reason);g_candidateReady=false;g_currentCandidate=false;g_layers.clear();g_replayLayers.clear();g_layerVisits.clear();g_layerBytes=0;g_ownedSubjects.clear();g_replacedSubjects.clear();g_pieceOwned=false;g_pieceReplaced=false;g_fastRectGate.active=0;g_fastRectGate.gafFastActive=0;g_fastRectGate.retainGafActive=0;
            for(auto& bucket:g_layerGrid)bucket.clear();
        }
    }
    bool TracksPixels(const void* pixels,int pitch)
    {
        if(!HasCandidate() || (g_tracking.copied && !g_tracking.copyFinished))return false;
        const void* base=g_tracking.copied ? g_tracking.display : g_tracking.pixels;
        int expected=g_tracking.copied ? g_tracking.displayPitch : g_tracking.pitch;
        unsigned height=g_tracking.copied ? g_tracking.displayHeight : g_tracking.placement.height;
        uintptr_t b=reinterpret_cast<uintptr_t>(base),p=reinterpret_cast<uintptr_t>(pixels);
        return base && pixels && pitch==expected && p>=b && p-b<static_cast<size_t>(pitch)*height;
    }
    bool CanCaptureSubject(const void* pixels,int pitch)
    {
        if(!TrackingActive() || !g_tracking.subject || g_tracking.copied || g_retainFrame)return false;
        uintptr_t base=reinterpret_cast<uintptr_t>(g_tracking.pixels),target=reinterpret_cast<uintptr_t>(pixels);
        return base && pixels && pitch==g_tracking.pitch && target>=base &&
            target-base<static_cast<size_t>(pitch)*g_tracking.placement.height;
    }
#ifdef TADR_GPU_SMOKE
    void BeginCaptureSmoke(const void* pixels,unsigned width,unsigned height,int pitch,const void* identity,bool backendReady)
    {
        InterlockedExchange(&g_armed,1);InterlockedExchange(&g_world,1);InterlockedExchange(&g_sceneHardware,1);
        InterlockedExchange(&g_allUnits,1);g_selected=identity;g_worldFrame.reset();g_trackingThread=0;
        FrameComposing(pixels,width,height,pitch);BeginSubject(identity);
        InterlockedExchange(&g_backendMode,backendReady?1:-1);InterlockedExchange(&g_backendGood,backendReady?1:0);InterlockedExchange(&g_forceCPU,0);
    }
    void CaptureSmokeBackend(bool ready)
    {InterlockedExchange(&g_backendMode,ready?1:-1);InterlockedExchange(&g_backendGood,ready?1:0);InterlockedExchange(&g_forceCPU,ready?0:1);}
    void CaptureSmokeNanoBatch(bool enabled){g_testNanoBatch=enabled;}
    void CaptureSmokeByteBudget(size_t bytes){g_layerBytes=bytes;}
    CaptureStats CaptureSmokeStats()
    {
        CaptureStats stats;stats.cachedSprites=static_cast<unsigned>(g_spriteAssets.size());stats.spriteBytes=g_spriteAssetBytes;
        auto visit=[&](const Layer& layer)
        {
            if(!layer.draw)return;
            if(layer.counted)++stats.models;
            if(layer.effect && layer.unit && layer.unit->skinned){if(layer.unit->skinned->shadow)++stats.shadows;else ++stats.weapons;}
            if(layer.sprite)++stats.sprites;if(layer.lineColor>=0)++stats.selections;
        };
        for(const auto& layer:g_layers)visit(layer);if(g_currentCandidate)visit(g_candidate);return stats;
    }
    bool CaptureSmokeReady(){return HasCandidate() && g_currentCandidate && g_readyFrame==g_tracking.placement.frame;}
    void EndCaptureSmoke(){FlushStockNano();g_stockNano.pixels=nullptr;EndSubject();InterlockedExchange(&g_armed,0);InterlockedExchange(&g_world,0);g_tracking.active=false;SyncWorldComposeGate();}
#endif
    void ObserveWrite(const void* pixels,int pitch,const RECT& input)
    {
        if(!TracksPixels(pixels,pitch))return;
        if(OwnDirectPiece())return;
        g_nanoTiles.clear();
        // The active 459200 draw consists only of this subject's model/shadow/
        // attached children. Once its full skeletal group is admitted, later
        // direct live-piece writes are replaced too. External effects/UI arrive
        // after EndSubject and still exclude their exact stock footprints.
        if(!g_tracking.copied && g_tracking.subject && g_currentCandidate && g_candidate.unit &&
            g_candidate.unit->skinned && g_subjectBlits==1 && g_subjectIdentity==g_candidate.identity)return;
        const void* base=g_tracking.copied ? g_tracking.display : g_tracking.pixels;
        int expected=g_tracking.copied ? g_tracking.displayPitch : g_tracking.pitch;
        unsigned height=g_tracking.copied ? g_tracking.displayHeight : g_tracking.placement.height;
        uintptr_t b=reinterpret_cast<uintptr_t>(base),p=reinterpret_cast<uintptr_t>(pixels);
        if(!base || !pixels || pitch!=expected || p<b || p-b>=static_cast<size_t>(pitch)*height)return;
        LONG ox=static_cast<LONG>((p-b)%pitch),oy=static_cast<LONG>((p-b)/pitch);
        if(input.left<-32768 || input.top<-32768 || input.right>32768 || input.bottom>32768)
        {RejectCandidate("unbounded-stock-write");return;}
        RECT bounds=input;OffsetRect(&bounds,ox,oy);
        FlushStockNanoIfOverlaps(bounds);
        if(EmptyOwnership(bounds))return;
        RECT intersection={};
        auto exclude=[&](Layer& layer)
        {
            if(!IntersectRect(&intersection,&bounds,&layer.rect))return;
            if(!RemainingOwnership(layer,intersection))return;
            RECT local=intersection;OffsetRect(&local,-layer.rect.left,-layer.rect.top);layer.mask.Erase(local,layer.unit->width);
        };
        if(g_currentCandidate || !InterlockedCompareExchange(&g_allUnits,0,0))exclude(g_candidate);
        VisitLayers(bounds,[&](unsigned index){exclude(g_layers[index]);return false;});SetOwnershipRect(bounds,0);
    }
    void ObserveLineWrite(const void* pixels,int pitch,int x0,int y0,int x1,int y1,const RECT* clip)
    {
        if(!TracksPixels(pixels,pitch) || OwnDirectPiece())return;
        const void* base=g_tracking.copied?g_tracking.display:g_tracking.pixels;
        const uintptr_t delta=reinterpret_cast<uintptr_t>(pixels)-reinterpret_cast<uintptr_t>(base);
        const LONG ox=static_cast<LONG>(delta%pitch),oy=static_cast<LONG>(delta/pitch);
        RECT bbox={(std::min)(x0,x1),(std::min)(y0,y1),(std::max)(x0,x1)+1,(std::max)(y0,y1)+1};
        if(clip && !IntersectRect(&bbox,&bbox,clip))return;
        RECT worldBox=bbox;OffsetRect(&worldBox,ox,oy);
        if(EmptyOwnership(worldBox))return;
        auto emit=[&](const RECT& r)
        {
            if(clip)
            {
                RECT c={};
                if(!IntersectRect(&c,&r,clip))return;
                ObserveWrite(pixels,pitch,c);
            }
            else ObserveWrite(pixels,pitch,r);
        };
        int dx=x1-x0,dy=y1-y0;
        const int xInc=dx>=0?1:-1;if(dx<0)dx=-dx;
        const int yInc=dy>=0?1:-1;if(dy<0)dy=-dy;
        const int dx2=dx<<1,dy2=dy<<1;
        int x=x0,y=y0;
        if(dx>dy)
        {
            int error=dy2-dx;
            int runY=y,runMinX=x,runMaxX=x;
            for(int i=0;i<=dx;++i)
            {
                if(y!=runY)
                {
                    emit(RECT{runMinX,runY,runMaxX+1,runY+1});
                    runY=y;runMinX=runMaxX=x;
                }
                else
                {
                    if(x<runMinX)runMinX=x;
                    if(x>runMaxX)runMaxX=x;
                }
                if(error>=0){error-=dx2;y+=yInc;}
                error+=dy2;x+=xInc;
            }
            emit(RECT{runMinX,runY,runMaxX+1,runY+1});
        }
        else
        {
            int error=dx2-dy;
            int runX=x,runMinY=y,runMaxY=y;
            for(int i=0;i<=dy;++i)
            {
                if(x!=runX)
                {
                    emit(RECT{runX,runMinY,runX+1,runMaxY+1});
                    runX=x;runMinY=runMaxY=y;
                }
                else
                {
                    if(y<runMinY)runMinY=y;
                    if(y>runMaxY)runMaxY=y;
                }
                if(error>=0){error-=dy2;x+=xInc;}
                error+=dx2;y+=yInc;
            }
            emit(RECT{runX,runMinY,runX+1,runMaxY+1});
        }
    }
    std::vector<unsigned> g_recoveryVisitScratch; // engine thread only; nested calls borrow separately
    void ObserveConservativeWrite(const void* pixels,int pitch,const RECT& input,bool exclude)
    {
        FlushStockNano();
        if(!g_frameOmitted || !g_softwareRegionRecovery || !TracksPixels(pixels,pitch) || OwnDirectPiece() ||
            (g_currentCandidate && g_tracking.subject && g_candidate.unit && g_candidate.unit->skinned && g_subjectBlits==1))
        {if(exclude)ObserveWrite(pixels,pitch,input);return;}
        const void* base=g_tracking.copied?g_tracking.display:g_tracking.pixels;
        uintptr_t delta=reinterpret_cast<uintptr_t>(pixels)-reinterpret_cast<uintptr_t>(base);
        RECT bounds=input;OffsetRect(&bounds,static_cast<LONG>(delta%pitch),static_cast<LONG>(delta/pitch));
        if(bounds.left<-32768 || bounds.top<-32768 || bounds.right>32768 || bounds.bottom>32768){RejectCandidate("unbounded-conservative-write");return;}
        if(TightSpriteOwnership() && EmptyOwnership(bounds))
        {
            if(exclude)g_nanoTiles.clear();
            return;
        }
        struct Visits
        {
            std::vector<unsigned> indices;
            Visits(){if(TightSpriteOwnership())indices.swap(g_recoveryVisitScratch);}
            ~Visits(){if(TightSpriteOwnership() && indices.capacity()<=MaxWorldLayers && indices.capacity()>g_recoveryVisitScratch.capacity()){indices.clear();indices.swap(g_recoveryVisitScratch);}}
        } visits;
        auto& layers=visits.indices;VisitLayers(bounds,[&](unsigned index)
        {
            const auto& layer=g_layers[index];RECT visible={};if(!layer.draw || !IntersectRect(&visible,&bounds,&layer.rect))return false;
            if(RemainingOwnership(layer,visible))layers.push_back(index);
            return false;
        });
        std::sort(layers.begin(),layers.end());
        try
        {
            for(unsigned index:layers)
            {
                auto& layer=g_layers[index];
                if(layer.nano>=0 || layer.preview || layer.sprite || layer.effect || layer.lineColor>=0 || layer.gpuPolyColor>=0 || layer.gpuTexturedQuad || layer.gpuGrayRect || layer.gpuGraySprite)RestoreOverlay(layer,&bounds);
                else if(layer.counted)g_softwareRegionRecovery(layer.identity,bounds);
            }
        }
        catch(...){RejectCandidate("conservative-recovery-failed");return;}
        if(exclude)ObserveWrite(pixels,pitch,input);
    }
    void ObserveDisplayWrite(const RECT* bounds)
    {
        if(!HasCandidate() || !g_tracking.copied)return;
        RECT all={0,0,static_cast<LONG>(g_tracking.displayWidth),static_cast<LONG>(g_tracking.displayHeight)};
        ObserveConservativeWrite(g_tracking.display,g_tracking.displayPitch,bounds ? *bounds : all);
    }
    bool CanOverwriteDisplay(const void* pixels,unsigned width,unsigned height,int pitch)
    {
        return HasCandidate() && g_tracking.copied && g_tracking.copyFinished && pixels==g_tracking.display && width==g_tracking.displayWidth && height==g_tracking.displayHeight && pitch==g_tracking.displayPitch;
    }
    void ObserveDisplayOverwrite(const RECT& bounds)
    {
        // Only a successful, proven destination-independent overlay copy/fill
        // may omit CPU reconstruction. Keyed/aliased/clipped operations retain it.
        if(!HasCandidate() || !g_tracking.copied)return;
        ObserveWrite(g_tracking.display,g_tracking.displayPitch,bounds);
    }
    void ObserveDisplayKeyedOverwrite(const RECT& bounds,const BYTE* srcPixels,int srcPitch,BYTE key)
    {
        // A 1:1 color-keyed 8-bit overlay blit never reads destination pixels:
        // non-key pixels overwrite the backbuffer (clear GPU ownership) and key
        // pixels leave the destination untouched (retain GPU ownership), with
        // zero CPU 3D model recovery.
        if(!HasCandidate() || !g_tracking.copied || !srcPixels || srcPitch<=0)return;
        if(TightSpriteOwnership() && EmptyOwnership(bounds))return;
        const LONG width=bounds.right-bounds.left,height=bounds.bottom-bounds.top;
        if(width<=0 || height<=0 || width>8192 || height>8192)return;
        RECT block={};bool active=false;
        auto flush=[&]()
        {
            if(!active)return;
            ObserveWrite(g_tracking.display,g_tracking.displayPitch,block);
            active=false;
        };
        for(LONG row=0;row<height;++row)
        {
            const BYTE* line=srcPixels+static_cast<size_t>(row)*srcPitch;
            LONG col=0;
            while(col<width)
            {
                while(col<width && line[col]==key)++col;
                const LONG begin=col;
                while(col<width && line[col]!=key)++col;
                if(col>begin)
                {
                    const RECT span={bounds.left+begin,bounds.top+row,bounds.left+col,bounds.top+row+1};
                    if(active && block.left==span.left && block.right==span.right && block.bottom==span.top)
                        block.bottom=span.bottom;
                    else
                    {
                        flush();
                        block=span;active=true;
                    }
                }
            }
        }
        flush();
    }
    void ImageSpan(const void* pixels,int pitch,const RECT& clip,int x,int y,unsigned begin,unsigned end,bool recover=false)
    {
        RECT span={x+static_cast<LONG>(begin),y,x+static_cast<LONG>(end),y+1},visible={};
        if(IntersectRect(&visible,&span,&clip)){if(recover)ObserveConservativeWrite(pixels,pitch,visible,false);ObserveWrite(pixels,pitch,visible);}
    }
    struct CoverageBlock {RECT rect={};bool active=false;};
    void FlushCoverage(CoverageBlock& block,const void* pixels,int pitch,const RECT& clip,bool recover)
    {
        if(!block.active)return;RECT visible={};if(IntersectRect(&visible,&block.rect,&clip)){if(recover)ObserveConservativeWrite(pixels,pitch,visible,false);ObserveWrite(pixels,pitch,visible);}block.active=false;
    }
    void MergeCoverage(CoverageBlock& block,const void* pixels,int pitch,const RECT& clip,int x,int y,unsigned begin,unsigned end,bool recover)
    {
#ifdef TADR_MODEL_TEST
        if(g_testNoCoverageMerge){ImageSpan(pixels,pitch,clip,x,y,begin,end,recover);return;}
#endif
        RECT span={x+static_cast<LONG>(begin),y,x+static_cast<LONG>(end),y+1};
        if(block.active && block.rect.left==span.left && block.rect.right==span.right && block.rect.bottom==span.top){block.rect.bottom=span.bottom;return;}
        FlushCoverage(block,pixels,pitch,clip,recover);block.rect=span;block.active=true;
    }
    std::vector<RECT> g_keyedBlockScratch;
    void ApplyBatchedKeyedRecovery(const void* pixels,int pitch,const std::vector<RECT>& blocks)
    {
        if(blocks.empty())return;
        FlushStockNano();
        if(!g_frameOmitted || !g_softwareRegionRecovery || !TracksPixels(pixels,pitch) || OwnDirectPiece() ||
            (g_currentCandidate && g_tracking.subject && g_candidate.unit && g_candidate.unit->skinned && g_subjectBlits==1))
        {
            for(const auto& b:blocks)ObserveWrite(pixels,pitch,b);
            return;
        }
        const void* base=g_tracking.copied?g_tracking.display:g_tracking.pixels;
        const uintptr_t delta=reinterpret_cast<uintptr_t>(pixels)-reinterpret_cast<uintptr_t>(base);
        const LONG ox=static_cast<LONG>(delta%pitch),oy=static_cast<LONG>(delta/pitch);
        RECT unionBox=blocks[0];
        for(size_t i=1;i<blocks.size();++i)
        {
            if(blocks[i].left<unionBox.left)unionBox.left=blocks[i].left;
            if(blocks[i].top<unionBox.top)unionBox.top=blocks[i].top;
            if(blocks[i].right>unionBox.right)unionBox.right=blocks[i].right;
            if(blocks[i].bottom>unionBox.bottom)unionBox.bottom=blocks[i].bottom;
        }
        OffsetRect(&unionBox,ox,oy);
        if(unionBox.left<-32768 || unionBox.top<-32768 || unionBox.right>32768 || unionBox.bottom>32768)
        {RejectCandidate("unbounded-conservative-write");return;}
        if(TightSpriteOwnership() && EmptyOwnership(unionBox)){g_nanoTiles.clear();return;}
        struct Visits
        {
            std::vector<unsigned> indices;
            Visits(){if(TightSpriteOwnership())indices.swap(g_recoveryVisitScratch);}
            ~Visits(){if(TightSpriteOwnership() && indices.capacity()<=MaxWorldLayers && indices.capacity()>g_recoveryVisitScratch.capacity()){indices.clear();indices.swap(g_recoveryVisitScratch);}}
        } visits;
        auto& layers=visits.indices;
        VisitLayers(unionBox,[&](unsigned index)
        {
            const auto& layer=g_layers[index];RECT visible={};
            if(!layer.draw || !IntersectRect(&visible,&unionBox,&layer.rect))return false;
            if(RemainingOwnership(layer,visible))layers.push_back(index);
            return false;
        });
        std::sort(layers.begin(),layers.end());
        if(!layers.empty())
        {
            for(unsigned index:layers)
            {
                auto& layer=g_layers[index];
                for(const auto& rawBlock:blocks)
                {
                    RECT block=rawBlock;OffsetRect(&block,ox,oy);
                    RECT hit={};if(!IntersectRect(&hit,&block,&layer.rect))continue;
                    if(!RemainingOwnership(layer,hit))continue;
                    if(layer.nano>=0 || layer.preview || layer.sprite || layer.effect || layer.lineColor>=0 || layer.gpuPolyColor>=0 || layer.gpuTexturedQuad || layer.gpuGrayRect || layer.gpuGraySprite)
                        RestoreOverlay(layer,&block);
                    else if(layer.counted)
                        g_softwareRegionRecovery(layer.identity,block);
                }
            }
            // Erase exact restored non-key blocks in one pass (matching ObserveWrite).
            g_nanoTiles.clear();
            for(const auto& rawBlock:blocks)
            {
                RECT block=rawBlock;OffsetRect(&block,ox,oy);
                for(unsigned index:layers)
                {
                    auto& layer=g_layers[index];RECT hit={};
                    if(!IntersectRect(&hit,&block,&layer.rect))continue;
                    OffsetRect(&hit,-layer.rect.left,-layer.rect.top);
                    layer.mask.Erase(hit,layer.unit->width);
                }
                SetOwnershipRect(block,0);
            }
            if(g_currentCandidate || !InterlockedCompareExchange(&g_allUnits,0,0))
            {
                for(const auto& rawBlock:blocks)
                {
                    RECT block=rawBlock;OffsetRect(&block,ox,oy);RECT hit={};
                    if(IntersectRect(&hit,&block,&g_candidate.rect) && RemainingOwnership(g_candidate,hit))
                    {OffsetRect(&hit,-g_candidate.rect.left,-g_candidate.rect.top);g_candidate.mask.Erase(hit,g_candidate.unit->width);}
                }
            }
        }
        else
        {
            for(const auto& b:blocks)ObserveWrite(pixels,pitch,b);
        }
    }
    bool CollectKeyedBlocks(const RECT& clip,int x,int y,unsigned width,unsigned height,const BYTE* data,BYTE key,bool compressed,RECT* out,unsigned capacity,unsigned& outCount)
    {
        outCount=0;
        __try
        {
            unsigned spans=0;CoverageBlock block={};
            for(unsigned row=0;row<height;++row)
            {
                if(!compressed)
                {
                    if(y+static_cast<int>(row)<clip.top || y+static_cast<int>(row)>=clip.bottom)continue;
                    unsigned col=0;const BYTE* source=data+static_cast<size_t>(row)*width;
                    while(col<width)
                    {
                        while(col<width && source[col]==key)++col;unsigned begin=col;
                        while(col<width && source[col]!=key)++col;
                        if(col>begin)
                        {
                            if(++spans>8192)return false;
                            RECT span={x+static_cast<LONG>(begin),y+static_cast<LONG>(row),x+static_cast<LONG>(col),y+static_cast<LONG>(row)+1};
                            if(block.active && block.rect.left==span.left && block.rect.right==span.right && block.rect.bottom==span.top)
                                block.rect.bottom=span.bottom;
                            else
                            {
                                if(block.active)
                                {
                                    RECT visible={};
                                    if(IntersectRect(&visible,&block.rect,&clip)){if(outCount>=capacity)return false;out[outCount++]=visible;}
                                }
                                block.rect=span;block.active=true;
                            }
                        }
                    }
                }
                else
                {
                    unsigned length=*reinterpret_cast<const WORD*>(data);data+=2;if(length>width*3+2)return false;
                    const BYTE* end=data+length;unsigned col=0;
                    while(data<end && col<width)
                    {
                        BYTE code=*data++;unsigned n=(code&1)?code>>1:(code>>2)+1;
                        if(n>width-col)return false;
                        if(!(code&1))
                        {
                            unsigned bytes=(code&2)?1:n;if(static_cast<size_t>(end-data)<bytes)return false;
                            data+=bytes;if(++spans>8192)return false;
                            RECT span={x+static_cast<LONG>(col),y+static_cast<LONG>(row),x+static_cast<LONG>(col+n),y+static_cast<LONG>(row)+1};
                            if(block.active && block.rect.left==span.left && block.rect.right==span.right && block.rect.bottom==span.top)
                                block.rect.bottom=span.bottom;
                            else
                            {
                                if(block.active)
                                {
                                    RECT visible={};
                                    if(IntersectRect(&visible,&block.rect,&clip)){if(outCount>=capacity)return false;out[outCount++]=visible;}
                                }
                                block.rect=span;block.active=true;
                            }
                        }
                        col+=n;
                    }
                    if(data>end)return false;data=end;
                }
            }
            if(block.active)
            {
                RECT visible={};
                if(IntersectRect(&visible,&block.rect,&clip)){if(outCount>=capacity)return false;out[outCount++]=visible;}
            }
            return true;
        }
        __except(EXCEPTION_EXECUTE_HANDLER){return false;}
    }
    bool KeyedCoverageRecover(const void* pixels,int pitch,const RECT& clip,int x,int y,unsigned width,unsigned height,const BYTE* data,BYTE key,bool compressed)
    {
        std::vector<RECT> blocks;
        blocks.swap(g_keyedBlockScratch);
        if(blocks.size()<8192)blocks.resize(8192);
        unsigned count=0;
        const bool ok=CollectKeyedBlocks(clip,x,y,width,height,data,key,compressed,blocks.data(),static_cast<unsigned>(blocks.size()),count);
        if(ok)
        {
            blocks.resize(count);
            ApplyBatchedKeyedRecovery(pixels,pitch,blocks);
        }
        if(blocks.capacity()<=8192 && blocks.capacity()>=g_keyedBlockScratch.capacity())
            blocks.swap(g_keyedBlockScratch);
        return ok;
    }
    bool KeyedCoverage(const void* pixels,int pitch,const RECT& clip,int x,int y,unsigned width,unsigned height,const BYTE* data,BYTE key,bool compressed,bool recover=false)
    {
        if(!data || width>4096 || height>4096 || static_cast<size_t>(width)*height>16*1024*1024)return false;
        if(OwnDirectPiece() || !MayOverlap(pixels,pitch,x,y,x+width,y+height))return true;
        if(recover)return KeyedCoverageRecover(pixels,pitch,clip,x,y,width,height,data,key,compressed);
        __try
        {
            unsigned spans=0;CoverageBlock block={};
            for(unsigned row=0;row<height;++row)
            {
                if(!compressed)
                {
                    if(y+static_cast<int>(row)<clip.top || y+static_cast<int>(row)>=clip.bottom)continue;
                    unsigned col=0;const BYTE* source=data+static_cast<size_t>(row)*width;
                    while(col<width)
                    {
                        while(col<width && source[col]==key)++col;unsigned begin=col;
                        while(col<width && source[col]!=key)++col;
                        if(col>begin){if(++spans>8192)return false;MergeCoverage(block,pixels,pitch,clip,x,y+row,begin,col,recover);}
                    }
                }
                else
                {
                    unsigned length=*reinterpret_cast<const WORD*>(data);data+=2;if(length>width*3+2)return false;
                    const BYTE* end=data+length;unsigned col=0;
                    while(data<end && col<width)
                    {
                        BYTE code=*data++;unsigned n=(code&1)?code>>1:(code>>2)+1;
                        if(n>width-col)return false;
                        if(!(code&1))
                        {
                            unsigned bytes=(code&2)?1:n;if(static_cast<size_t>(end-data)<bytes)return false;
                            data+=bytes;if(++spans>8192)return false;
                            MergeCoverage(block,pixels,pitch,clip,x,y+row,col,col+n,recover);
                        }
                        col+=n;
                    }
                    if(data>end)return false;data=end;
                }
            }
            FlushCoverage(block,pixels,pitch,clip,recover);return true;
        }
        __except(EXCEPTION_EXECUTE_HANDLER){return false;}
    }
    void ObserveRemappedSpriteWrite(const void* pixels,int pitch,const RECT& clip,int x,int y,unsigned width,unsigned height,const BYTE* data,BYTE key)
    {
        if(TracksPixels(pixels,pitch) && !g_tracking.copied)++g_cpuSpriteProfile.overwriteOnly;
        ObserveImageWrite(pixels,pitch,clip,x,y,width,height,data,key,true,false);
    }
    void ObserveImageWrite(const void* pixels,int pitch,const RECT& clip,int x,int y,unsigned width,unsigned height,const BYTE* data,BYTE key,bool compressed,bool recoverBackground)
    {
        if(!TracksPixels(pixels,pitch))return;
        const void* base=g_tracking.copied?g_tracking.display:g_tracking.pixels;
        uintptr_t delta=reinterpret_cast<uintptr_t>(pixels)-reinterpret_cast<uintptr_t>(base);int64_t ox=delta%pitch,oy=delta/pitch;
        int64_t right=(std::min)(static_cast<int64_t>(clip.right)+1,static_cast<int64_t>(g_tracking.copied?g_tracking.displayWidth:g_tracking.canvasWidth)-ox);
        int64_t bottom=(std::min)(static_cast<int64_t>(clip.bottom)+1,static_cast<int64_t>(g_tracking.copied?g_tracking.displayHeight:g_tracking.canvasHeight)-oy);
        int64_t left=(std::max)(static_cast<int64_t>(clip.left),-ox),top=(std::max)(static_cast<int64_t>(clip.top),-oy);
        if(left>=right || top>=bottom || static_cast<int64_t>(x)+width<=left || x>=right || static_cast<int64_t>(y)+height<=top || y>=bottom)return;
        if(width>8192 || height>8192){RejectCandidate("invalid-visible-image-write");return;}
        RECT bounds={static_cast<LONG>(left),static_cast<LONG>(top),static_cast<LONG>(right),static_cast<LONG>(bottom)},input={x,y,x+static_cast<LONG>(width),y+static_cast<LONG>(height)},visible={};
        if(IntersectRect(&visible,&input,&bounds) && !KeyedCoverage(pixels,pitch,bounds,x,y,width,height,data,key,compressed,recoverBackground))ObserveConservativeWrite(pixels,pitch,visible);
    }
    void ObserveBlit(const void* pixels,int width,int height,int pitch,const RECT& clip,int x,int y,unsigned sourceWidth,unsigned sourceHeight,DWORD caller,bool nativeSource,int sourceHotX,int sourceHotY,BYTE sourceKey,const BYTE* sourcePixels,bool compressed)
    {
        if(!ObservingBlits())return;
        if(g_previewDrawing && !g_layers.empty() && pixels==g_previewPixels && pitch==g_previewPitch && sourcePixels && !compressed && sourceWidth<=2048 && sourceHeight<=2048)
        {
            auto& preview=g_layers.back();
            for(unsigned row=0;row<sourceHeight;++row)for(unsigned col=0;col<sourceWidth;++col)
            {
                int px=x+col,py=y+row;BYTE value=sourcePixels[static_cast<size_t>(row)*sourceWidth+col];
                if(value==sourceKey || px<clip.left || px>clip.right || py<clip.top || py>clip.bottom || px<preview.rect.left || px>=preview.rect.right || py<preview.rect.top || py>=preview.rect.bottom)continue;
                size_t at=static_cast<size_t>(py-preview.rect.top)*preview.unit->width+px-preview.rect.left;
                preview.softwarePixels[at]=value;preview.softwareMask[at]=255;
            }
            return;
        }
        if(width<1 || height<1 || width>8192 || height>8192 || pitch<width || pitch>16384 ||
            sourceWidth>8192 || sourceHeight>8192 || x<-16384 || x>16384 || y<-16384 || y>16384 ||
            clip.left<-16384 || clip.top<-16384 || clip.right>16384 || clip.bottom>16384)return;
        if(g_tracking.copied)
        {
            RECT input={x,y,x+static_cast<LONG>(sourceWidth),y+static_cast<LONG>(sourceHeight)};
            RECT bounds={clip.left,clip.top,clip.right+1,clip.bottom+1},written={};
            if(IntersectRect(&written,&input,&bounds) && !KeyedCoverage(pixels,pitch,bounds,x,y,sourceWidth,sourceHeight,sourcePixels,sourceKey,compressed))ObserveWrite(pixels,pitch,written);
            return;
        }
        uintptr_t base=reinterpret_cast<uintptr_t>(g_tracking.pixels),target=reinterpret_cast<uintptr_t>(pixels);
        size_t bytes=static_cast<size_t>(g_tracking.pitch)*g_tracking.placement.height;
        if(pitch!=g_tracking.pitch || target<base || target-base>=bytes)
        {
            if(g_tracking.subject && g_mismatchLogs++<3)Log("PLACEMENT targetMismatch frame=%u targetPixels=%p composedPixels=%p targetPitch=%d composedPitch=%d caller=%08lX",g_tracking.placement.frame,pixels,g_tracking.pixels,pitch,g_tracking.pitch,caller);
            return;
        }
        int offsetX=static_cast<int>((target-base)%pitch),offsetY=static_cast<int>((target-base)/pitch);
        RECT bounds={std::max(0L,clip.left),std::max(0L,clip.top),std::min(static_cast<LONG>(width),clip.right+1),std::min(static_cast<LONG>(height),clip.bottom+1)};
        RECT input={x,y,x+static_cast<LONG>(sourceWidth),y+static_cast<LONG>(sourceHeight)},rect;
        if(!IntersectRect(&rect,&input,&bounds))return;
        OffsetRect(&rect,offsetX,offsetY);RECT frame={0,0,static_cast<LONG>(g_tracking.placement.width),static_cast<LONG>(g_tracking.placement.height)};
        if(!IntersectRect(&rect,&rect,&frame))return;
        Placement& p=g_tracking.placement;
        if(g_tracking.subject && ((caller>=0x00459200 && caller<=0x004597B0) || caller==0x004597D8))
        {
            if(g_visibleSubjects.insert(g_subjectIdentity).second)++g_tracking.subjects;
            if(!p.valid)p.rect=rect;else UnionRect(&p.rect,&p.rect,&rect);
            p.valid=true;++p.blits;++g_subjectBlits;
            if(g_subjectBlits==1)g_subjectBounds=rect;else UnionRect(&g_subjectBounds,&g_subjectBounds,&rect);
            OffsetRect(&bounds,offsetX,offsetY);
            RECT full=input;OffsetRect(&full,offsetX,offsetY);
            CandidateBlit(nativeSource?full:rect,bounds,sourceWidth,sourceHeight,nativeSource,sourceHotX,sourceHotY,sourceKey);
            // Admitted skeletal layers compose in painter order on a clean
            // shared background. Their stock sprites must not mask each other.
            // A stock/unsupported/multiple-blit subject still occludes older
            // layers across ALL its draws, including any earlier tentative one.
            if(InterlockedCompareExchange(&g_allUnits,0,0) && !g_layers.empty() &&
                (!g_currentCandidate || !g_candidate.unit->skinned))
            {
                bool current=g_currentCandidate;g_currentCandidate=false;
                if(sourcePixels && !compressed && nativeSource && g_subjectBlits==1)
                {RECT keyClip={clip.left,clip.top,clip.right+1,clip.bottom+1};if(!KeyedCoverage(pixels,pitch,keyClip,x,y,sourceWidth,sourceHeight,sourcePixels,sourceKey,false))ObserveConservativeWrite(g_tracking.pixels,g_tracking.pitch,g_subjectBounds);}
                else ObserveConservativeWrite(g_tracking.pixels,g_tracking.pitch,g_subjectBounds);
                g_currentCandidate=current;
            }
        }
        else if(p.valid)
        {
            ++p.later;RECT intersection;if(IntersectRect(&intersection,&p.rect,&rect))++p.overlaps;
            RECT local=rect;OffsetRect(&local,-offsetX,-offsetY);RECT sourceClip=bounds;
            if(!KeyedCoverage(pixels,pitch,sourceClip,x,y,sourceWidth,sourceHeight,sourcePixels,sourceKey,compressed))ObserveWrite(pixels,pitch,local);
        }
    }
    void FramePresented(bool stockMenu)
    {
        ProducerFrameEnd timing(stockMenu);
        PumpModelLog();
        if(g_ownedConnect && !stockMenu)InterlockedIncrement(&producerPresents);
        if(stockMenu)
        {
            g_frameOmitted=false;SaveCapturedScene();
#if HARDWARE_RENDERER_ENABLE && !defined(TADR_MODEL_TEST)
            InterlockedExchange(&g_hwCursorClearStockStamp,0);
            InterlockedExchange(&g_hwCursorClearStockGen,0);
            g_hwCursorPendingClearLocal=false;g_hwCursorPendingClearGen=0;g_dialogCursorActive=false;g_hwCursorBackoffUntil=0;
            TDrawDisplayClearHardwareCursor();
#endif
        }
        else if(TrackingActive() && !g_pendingFrame && !g_retainFrame)RecoverSoftware();
        // A full CPU frame is confirmed only AFTER the real engine flip/blit.
        // Keep this sticky across composition/copy to cover backend races.
        if(!g_frameOmitted)ConfirmCPUFlip();
        if(g_pendingSimulationAudit)
        {
            AcquireSRWLockExclusive(&g_mailboxLock);
            if(!stockMenu)
            {
                g_simulationAudit.swap(g_pendingSimulationAudit);
                InterlockedExchange(&g_simulationAuditReady,1);
            }
            ReleaseSRWLockExclusive(&g_mailboxLock);
            g_pendingSimulationAudit.reset();
        }
#if HARDWARE_RENDERER_ENABLE && !defined(TADR_MODEL_TEST)
        if(!stockMenu)
        {
            if(EngineCursorHidden() && TDrawDisplayGetHardwareCursor()!=nullptr)
            {
                g_hwCursorPendingClearLocal=false;g_hwCursorPendingClearGen=0;
                InterlockedExchange(&g_hwCursorClearStockStamp,0);
                InterlockedExchange(&g_hwCursorClearStockGen,0);
                TDrawDisplayClearHardwareCursor();
            }
            else if(g_hwCursorPendingClearLocal && !g_retainFrame && !g_pendingFrame)
            {
                // Hand-off frame went out on the stock surface (e.g. 0-unit corner or
                // non-compose frame). Clear Windows' cursor right after Vulkan presents
                // the commit stamp that NativeFrameCommit::~NativeFrameCommit publishes.
                LONG targetStamp=InterlockedCompareExchange(&g_nativeCommitStamp,0,0)+2;
                if(!targetStamp)targetStamp=2;
                InterlockedExchange(&g_hwCursorClearStockGen,g_hwCursorPendingClearGen);
                InterlockedExchange(&g_hwCursorClearStockStamp,targetStamp);
                g_hwCursorPendingClearLocal=false;g_hwCursorPendingClearGen=0;
                if(!TrackingActive())
                {
                    AcquireSRWLockExclusive(&g_mailboxLock);
                    g_worldFrame.reset();
                    ReleaseSRWLockExclusive(&g_mailboxLock);
                }
            }
        }
#endif
        if(!TrackingActive())return;
        Placement p=g_tracking.placement;
        InterlockedExchange(&g_visibleCount,static_cast<LONG>(g_tracking.subjects));
        if(!InterlockedCompareExchange(&g_sceneHardware,0,0))PresentedCounts(0,g_tracking.subjects);
        p.valid=p.valid && g_tracking.copied;
        AcquireSRWLockExclusive(&g_mailboxLock);g_placement=p;g_placementAt=GetTickCount();
        if(!g_retainFrame)
        {
            // g_pendingFrame was already snapshotted atomically under BeginDisplayLock();
            // do not discard it if TA's cursor thread bumps g_displayEpoch after unlock.
            g_worldFrame=g_pendingFrame;g_worldAt=GetTickCount();
        }
        ReleaseSRWLockExclusive(&g_mailboxLock);
        g_pendingFrame.reset();
        if(g_placementLogs++<3 || (p.valid && p.frame%500==0))Log("PLACEMENT frame=%u matched=%u copied=%u gameSize=%ux%u rect=(%ld,%ld,%ld,%ld) selectedBlits=%u laterKeyedBlits=%u possibleOverlaps=%u worldPacket=%u",p.frame,p.valid,g_tracking.copied,p.width,p.height,p.rect.left,p.rect.top,p.rect.right,p.rect.bottom,p.blits,p.later,p.overlaps,g_worldFrame!=nullptr);
        if(p.frame%500==0)Log("COMMAND-COST frame=%u image=%u rect=%u line=%u circle=%u copy=%u tile=%u font=%u compound=%u particles=%u polygon=%u texturedQuad=%u solidRect=%u earlyRejectedRect=%u earlyRejectedTile=%u earlyRejectedTarget=%u earlyRejectedSolidRect=%u",p.frame,g_commandCounts[0],g_commandCounts[1],g_commandCounts[2],g_commandCounts[3],g_commandCounts[4],g_commandCounts[5],g_commandCounts[6],g_commandCounts[7],g_commandCounts[8],g_commandCounts[9],g_commandCounts[10],g_commandCounts[11],g_commandRejects[1],g_commandRejects[5],g_commandRejects[0],g_commandRejects[11]);
        g_tracking.active=false;g_tracking.subject=false;g_fastRectGate.active=0;g_fastRectGate.gafFastActive=0;g_fastRectGate.retainGafActive=0;SyncWorldComposeGate();
    }
    void PublishSimulationAudit(std::shared_ptr<const PostSimulationScene::Packet> packet)
    {
        g_pendingSimulationAudit=std::move(packet);
    }
    void EnableSimulationTiming(bool enabled){simulationTimingInstalled=enabled;}
    void NoteSimulationStart(DWORD tick)
    {
        LARGE_INTEGER now;QueryPerformanceCounter(&now);
        simulationTiming.Begin(now.QuadPart,tick);
    }
    void NoteSimulationEnd(DWORD tick)
    {
        if(!simulationTiming.start)return;
        LARGE_INTEGER now;QueryPerformanceCounter(&now);
        simulationTiming.End(now.QuadPart,tick);
    }
    void MarkWorldDrawPhase(unsigned phase)
    {
        auto& timing=producerTiming;
        if(!timing.begin || timing.thread!=GetCurrentThreadId() || phase>=timing.phaseStamps.size())return;
        LARGE_INTEGER now;QueryPerformanceCounter(&now);
        timing.phaseStamps[phase]=now.QuadPart;
    }
#ifdef TADR_MODEL_TEST
    bool VerifyPublishedSceneForTest(){return VerifySimulationAudit();}
    bool SimulationTimingSmoke()
    {
        SimulationTiming timing;
        timing.End(75,9);
        timing.Begin(110,10);
        timing.End(140,12);
        timing.Begin(150,12);
        timing.End(154,13);
        timing.Begin(157,13);
        const auto work=timing.Take(100,160);
        if(work.first!=110 || work.last!=154 || work.batches!=2 || work.ticks!=3 || work.elapsed!=34)return false;
        timing.End(170,14);
        if(timing.Take(160,180).batches)return false;
        timing.Begin(180,14);
        timing.End(185,13);
        if(timing.Take(175,190).batches)return false;
        timing.Begin(180,14);
        timing.End(185,15);
        if(timing.Take(181,190).batches)return false;
        timing.Begin(180,0xffffffffu);
        timing.End(185,0);
        const auto wrapped=timing.Take(175,190);
        return wrapped.batches==1 && wrapped.ticks==1 && wrapped.elapsed==5;
    }
#endif
    void FrameCopied()
    {
        if(producerTiming.begin && !producerTiming.copied && producerTiming.thread==GetCurrentThreadId())
        {
            LARGE_INTEGER now;QueryPerformanceCounter(&now);
            producerTiming.copied=now.QuadPart;
        }
        if(TrackingActive() && g_tracking.copied)
        {
            g_tracking.copyFinished=true;
            // The complete GUI copy erased earlier asynchronous display writes.
            g_copiedEpoch=InterlockedCompareExchange(&g_displayEpoch,0,0);
            if(g_candidateReady)
            {
                g_candidate.displayEpoch=g_copiedEpoch;
                if(g_tracking.display && g_tracking.displayWidth && g_tracking.displayHeight)
                    PrepareStockNano(g_tracking.display,g_tracking.displayWidth,g_tracking.displayHeight,g_tracking.displayPitch);
            }
            SyncFastRectGate();
        }
    }
    bool PrepareFinalFrame()
    {
        if(TrackingActive() && g_candidateReady && g_candidate.displayEpoch!=InterlockedCompareExchange(&g_displayEpoch,0,0))
        {Refused("concurrent-display-write");RecoverSoftware();g_candidateReady=false;return false;}
        return TrackingActive() && g_candidateReady && g_candidate.displayEpoch==InterlockedCompareExchange(&g_displayEpoch,0,0) && g_tracking.copied && g_tracking.copyFinished &&
            InterlockedCompareExchange(&g_world,0,0) && InterlockedCompareExchange(&g_sceneHardware,0,0);
    }
    void FinalSurfaceUnavailable(HRESULT result)
    {
        RecoverSoftware();
        static unsigned count=0;
        if(++count<=3 || count%1000==0)Log("FALLBACK stage=final-surface-lock frame=%u HRESULT=%08lX",g_tracking.placement.frame,result);
    }
    void CaptureFinalFrame(const void* pixels,unsigned width,unsigned height,int pitch)
    {
        FlushStockNano();
        g_pendingFrame.reset();
        if(!PrepareFinalFrame() || pixels!=g_tracking.display || width!=g_candidate.width || height!=g_candidate.height ||
            pitch!=g_tracking.displayPitch || static_cast<size_t>(width)*height>16*1024*1024){Refused("final-surface-metadata");RecoverSoftware();return;}
        try
        {
            size_t eligible=OwnedCoverageCount(g_candidate.mask);
            if(InterlockedCompareExchange(&g_allUnits,0,0))
            {
                eligible=0;
                size_t write=0;
                for(size_t read=0;read<g_layers.size();++read)
                {
                    size_t count=OwnedCoverageCount(g_layers[read].mask);
                    if(!count && !g_layers[read].cpuSkipped)continue;
                    eligible+=count;
                    if(write!=read)g_layers[write]=std::move(g_layers[read]);
                    ++write;
                }
                g_layers.resize(write);
            }
            static unsigned captures=0;
            if(!eligible){RecoverSoftware();return;}
            // At thousands of engine frames per second, copy only after the
            // display thread has consumed the previous complete owned frame.
            // A bounded timeout prevents an unavailable backend stalling capture.
            AcquireSRWLockShared(&g_mailboxLock);
            bool waiting=g_worldFrame &&
                static_cast<LONG>(g_worldFrame->frame)!=InterlockedCompareExchange(&g_consumedFrame,0,0) &&
                GetTickCount()-g_worldAt<100;
            ReleaseSRWLockShared(&g_mailboxLock);
            if(waiting
#if HARDWARE_RENDERER_ENABLE && !defined(TADR_MODEL_TEST)
                && !g_hwCursorPendingClearLocal
#endif
                )
            {
                static unsigned skipped=0;
                if(++skipped<=3 || skipped%1000==0)Log("COALESCE skipped=%u frame=%u reason=previous-owned-frame-not-consumed indexedSnapshotCopied=0",skipped,g_candidate.frame);
                RecoverSoftware();g_retainFrame=true;g_candidateReady=false;return;
            }
            LARGE_INTEGER begin,end,frequency;QueryPerformanceCounter(&begin);
            auto owned=AcquireFrameSlot();
            if(!owned){Refused("owned-frame-pool-busy");RecoverSoftware();g_candidateReady=false;return;}
            // Allocate and copy the final surface before moving g_candidate or
            // swapping g_layers so any allocation/copy failure still has intact
            // layers for RecoverSoftware().
            owned->indices.resize(static_cast<size_t>(width)*height);RECT all={0,0,static_cast<LONG>(width),static_cast<LONG>(height)};
            if(!CopyRows(owned->indices.data(),static_cast<const BYTE*>(pixels),pitch,all)){RecoverSoftware();g_candidateReady=false;return;}
#if HARDWARE_RENDERER_ENABLE && !defined(TADR_MODEL_TEST)
            owned->clearHardwareCursorGen=g_hwCursorPendingClearLocal?g_hwCursorPendingClearGen:0;
            g_hwCursorPendingClearLocal=false;g_hwCursorPendingClearGen=0;
#else
            owned->clearHardwareCursorGen=0;
#endif
            LARGE_INTEGER visualClock,visualFrequency;QueryPerformanceCounter(&visualClock);QueryPerformanceFrequency(&visualFrequency);owned->visualClock=visualClock.QuadPart;owned->visualFrequency=visualFrequency.QuadPart;
            owned->recoveryGeometry.reset();owned->width=width;owned->height=height;owned->frame=g_candidate.frame;owned->displayEpoch=g_candidate.displayEpoch;
#if HARDWARE_RENDERER_ENABLE
            owned->nativeSceneEpoch=InterlockedCompareExchange(&g_nativeSceneEpoch,0,0);
#endif
            owned->subjects=g_tracking.subjects;
            owned->serial=g_candidate.serial;owned->rect=g_candidate.rect;owned->unit=std::move(g_candidate.unit);
            owned->background=std::move(g_candidate.background);owned->mask=std::move(g_candidate.mask);
            RecycleLayers(owned->layers);
            if(!g_layers.empty())
            {
                for(auto& layer:g_layers)layer.recoveryGeometry.reset();
                static_cast<Layer&>(*owned)=g_layers.front(); // Legacy diagnostic fields mirror the first layer.
                owned->layers.swap(g_layers); // Reuse the retired slot's ledger capacity next frame.
            }
            owned->hasBasePalette=false;
            for(const auto& layer:owned->layers)
            {
                if(layer.unit && !layer.hasLineRgba)
                {
                    memcpy(owned->basePalette,layer.unit->palette,sizeof(owned->basePalette));
                    memcpy(g_lastFramePalette,layer.unit->palette,sizeof(g_lastFramePalette));
                    g_lastFramePaletteValid=true;
                    owned->hasBasePalette=true;
                    break;
                }
            }
            if(!owned->hasBasePalette)
            {
                if(owned->unit && !owned->hasLineRgba)
                {
                    memcpy(owned->basePalette,owned->unit->palette,sizeof(owned->basePalette));
                    memcpy(g_lastFramePalette,owned->unit->palette,sizeof(g_lastFramePalette));
                    g_lastFramePaletteValid=true;
                    owned->hasBasePalette=true;
                }
                else if(g_lastFramePaletteValid)
                {
                    memcpy(owned->basePalette,g_lastFramePalette,sizeof(owned->basePalette));
                    owned->hasBasePalette=true;
                }
            }
            // Remove our software sprite in the OWNED indexed snapshot before
            // scaling the terrain. Restoring a nearest-filtered rectangle after
            // scaling made its boundary visible against the surrounding terrain.
            // Later stock effects/UI have zero mask and retain their final pixels.
            owned->backgroundPrepared=owned->unit && owned->unit->skinned &&
                std::all_of(owned->layers.begin(),owned->layers.end(),[](const Layer& layer){return !!layer.unit->skinned;});
            if(owned->backgroundPrepared)
            {
                auto restore=[&](const Layer& layer)
                {
                    if(layer.cpuSkipped || layer.background.size()!=layer.mask.size())return;
                    for(int y=(std::max)(0L,layer.rect.top);y<(std::min)(static_cast<LONG>(height),layer.rect.bottom);++y)
                    {
                        size_t row=static_cast<size_t>(y-layer.rect.top)*layer.unit->width;
                        const BYTE* mask=layer.mask.data()+row;const BYTE* end=mask+layer.unit->width;
                        const BYTE* at=mask;
                        while(at<end)
                        {
                            at=static_cast<const BYTE*>(memchr(at,255,end-at));if(!at)break;
                            const BYTE* stop=static_cast<const BYTE*>(memchr(at,0,end-at));if(!stop)stop=end;
                            size_t x=at-mask;
                            memcpy(owned->indices.data()+static_cast<size_t>(y)*width+layer.rect.left+x,layer.background.data()+row+x,stop-at);at=stop;
                        }
                    }
                };
                // Undo the latest CPU sprite first: its saved background can
                // contain earlier native subjects' CPU sprites. Reversing the
                // draw order removes all of them before GPU painter composition.
                if(owned->layers.empty())restore(*owned);else for(auto it=owned->layers.rbegin();it!=owned->layers.rend();++it)restore(*it);
            }
            owned->independentLights=g_independentLights;owned->independentLightPixels=g_independentLightPixels;owned->stockWorldSprites=g_stockWorldSprites;owned->stockWorldPixels=g_stockWorldPixels;owned->stockWorldLights=g_stockWorldLights;owned->stockLightPixels=g_stockLightPixels;
            CacheWorldStatistics(*owned,eligible); // reuse the admission scan; no second mask read on the backend
            owned->recoveryCache=GpuModels::RecoveryCacheStatistics();owned->cpuSprites=g_cpuSpriteProfile;owned->stockNano=g_stockNano.profile;owned->nanoDots=g_nanoAccepted+owned->stockNano.dots;owned->nanoTiles=g_nanoBatches+owned->stockNano.tiles;owned->cpuSprites.cacheBytes=g_cpuMapBytes+g_cpuRawScratch.capacity();owned->coverageBytes=WorldCoverageBytes();owned->compactMasks=0;owned->logicalMaskBytes=owned->denseMaskBytes=0;for(const auto& layer:owned->layers){owned->compactMasks+=layer.mask.Compact();owned->logicalMaskBytes+=layer.mask.size();owned->denseMaskBytes+=layer.mask.ResidentBytes();}
            owned->recoveryOps.swap(g_recoveryOps);g_recoveryOps.clear();
            for(auto& op:owned->recoveryOps)if(!op.copied){OffsetRect(&op.bounds,g_tracking.copyX,g_tracking.copyY);op.copied=true;}
            StabilizeAirTies(*owned);
            owned->emptyOverlapRejects=g_emptyOverlapRejects;owned->preparedGeometryKiB=static_cast<unsigned>((16*1024*1024-g_recoveryGeometryRemaining)/1024);owned->layerLimitRejects=g_layerLimitRejects;owned->sourceHits=g_sourceHits;owned->spriteDecodes=g_spriteDecodes;owned->unitSnapshotMs=g_unitSnapshotMs;owned->effectSnapshotMs=g_effectSnapshotMs;owned->spriteSnapshotMs=g_spriteSnapshotMs;owned->overlayRecoveryMs=g_overlayRecoveryMs;owned->effectRasterizations=g_effectRasterizations;owned->effectTileHits=g_effectTileHits;
            owned->modelCaptureCosts=ModelCapture::Profile();
            auto delta=[](uint64_t now,uint64_t before){return now>=before?now-before:0;};
            auto& costs=owned->modelCaptureCosts;const auto& start=g_modelCaptureBegin;
            costs.requests=delta(costs.requests,start.requests);costs.hits=delta(costs.hits,start.hits);costs.misses=delta(costs.misses,start.misses);costs.comparisons=delta(costs.comparisons,start.comparisons);costs.evictions=delta(costs.evictions,start.evictions);
            costs.normalFaces=delta(costs.normalFaces,start.normalFaces);costs.uncachedNormalFacesSkipped=delta(costs.uncachedNormalFacesSkipped,start.uncachedNormalFacesSkipped);costs.shadeTableBytes=delta(costs.shadeTableBytes,start.shadeTableBytes);
            costs.stampTicks=delta(costs.stampTicks,start.stampTicks);costs.lookupTicks=delta(costs.lookupTicks,start.lookupTicks);costs.buildTicks=delta(costs.buildTicks,start.buildTicks);
            costs.sharedEffectRequests=delta(costs.sharedEffectRequests,start.sharedEffectRequests);costs.sharedEffectHits=delta(costs.sharedEffectHits,start.sharedEffectHits);costs.sharedEffectBytes=delta(costs.sharedEffectBytes,start.sharedEffectBytes);costs.stableEffectRequests=delta(costs.stableEffectRequests,start.stableEffectRequests);costs.stableEffectHits=delta(costs.stableEffectHits,start.stableEffectHits);
            LARGE_INTEGER surfaceFrequency;QueryPerformanceFrequency(&surfaceFrequency);double surfaceMs=1000.0/surfaceFrequency.QuadPart;
            owned->displayMutexMs=g_surfaceLockTicks[2]*surfaceMs;owned->backSurfaceLockMs=g_surfaceLockTicks[0]*surfaceMs;owned->snapshotSurfaceLockMs=g_surfaceLockTicks[1]*surfaceMs;owned->priorSurfacePresentMs=g_surfacePresentTicks*surfaceMs;owned->priorSurfacePresentFrame=g_surfacePresentFrame;
            owned->nativePrepareMs=g_nativePrepareMs;owned->composeThreadCycles=0;
            if(g_composeCycleBegin){auto cycles=ComposeThreadCycles();if(cycles>=g_composeCycleBegin)owned->composeThreadCycles=cycles-g_composeCycleBegin;}
            owned->finalSnapshotMs=Since(begin);
            owned->composeMs=Since(g_composeStart);owned->recoveryMs=g_recoveryMs;owned->recoveryCalls=g_recoveryCalls;owned->recoveryCaches=g_recoveryCaches;owned->recoveryPixels=g_recoveryPixels;
            owned->queuedPolygons=g_queuedPolygons;
            owned->earlyChecks=g_earlyChecks;owned->earlyDraws=g_earlyDraws;
            owned->poseOnlyDraws=g_poseOnlyDraws;owned->cleanCacheDraws=g_cleanCacheDraws;
            owned->battleSprites=g_battleSprites;owned->battleModels=g_battleModels;owned->battleFlashes=g_battleFlashes;
            owned->battleFullPasses=g_battleFullPasses;owned->battleFlashPasses=g_battleFlashPasses;
            owned->particleSprites=g_particleSprites;owned->particleBatches=g_particleBatches;
            if(producerTiming.thread==GetCurrentThreadId())
            {
                producerTiming.windowUnitSnapMs+=owned->unitSnapshotMs;
                producerTiming.windowPrepareMs+=owned->nativePrepareMs;
                producerTiming.windowRecoveryMs+=owned->recoveryMs;
                producerTiming.windowOverlayRecMs+=owned->overlayRecoveryMs;
                producerTiming.windowRecoveryCalls+=owned->recoveryCalls;
                producerTiming.windowFinalSnapMs+=owned->finalSnapshotMs;
                producerTiming.windowFlipMs+=owned->priorSurfacePresentMs;
                ++producerTiming.windowHwFrames;
            }
            g_pendingFrame=std::move(owned);g_candidateReady=false;
            QueryPerformanceCounter(&end);
            if(++captures<=3 || captures%500==0)
            {
                Log("WORLD capture=%u frame=%u units=%u eligible=%u pixels=%u ownership=stock-draw-commands sameColourWrites=excluded pageGuards=0 snapshot=final-DDraw-surface",captures,g_pendingFrame->frame,static_cast<unsigned>(g_pendingFrame->layers.empty() ? 1 : g_pendingFrame->layers.size()),static_cast<unsigned>(eligible),static_cast<unsigned>(g_pendingFrame->mask.size()));
                QueryPerformanceFrequency(&frequency);Log("FRAME-COST frame=%u finalSnapshotMs=%.3f indexedSnapshotBytes=%u originalCPURaster=eligible-skipped skippedGroups=%u",g_pendingFrame->frame,(end.QuadPart-begin.QuadPart)*1000.0/frequency.QuadPart,static_cast<unsigned>(g_pendingFrame->indices.size()),ReplacedCount());}
        }
        catch(...){RecoverSoftware();g_candidateReady=false;}
    }
    const char* WorldStatus()
    {
        if(!InterlockedCompareExchange(&g_world,0,0))return "";
        LONG percent=InterlockedCompareExchange(&g_worldPercent,0,0);
        if(!InterlockedCompareExchange(&g_armed,0,0) || !InterlockedCompareExchange(&g_sceneHardware,0,0) || percent<1)return " | NATIVE stock";
        static char state[64];sprintf_s(state," | Native %ld units / %ld%%",InterlockedCompareExchange(&g_nativeCount,0,0),percent);return state;
    }
    bool SurfaceTimingActive(){return TrackingActive() && (g_candidateReady || g_pendingFrame) && InterlockedCompareExchange(&g_sceneHardware,0,0);}
    void RecordSurfaceCost(unsigned stage,LONGLONG ticks)
    {
        if(GetCurrentThreadId()!=g_trackingThread || ticks<0)return;
        if(stage<2)g_surfaceLockTicks[stage]+=static_cast<uint64_t>(ticks);
        else if(stage==3)g_surfaceLockTicks[2]+=static_cast<uint64_t>(ticks);
        else if(stage==2){g_surfacePresentTicks=static_cast<uint64_t>(ticks);g_surfacePresentFrame=g_tracking.placement.frame;}
    }
    void BeginDisplayLock()
    {
        if(!WorldEnabled() && !g_displayDepth)return;
        InitOnceExecuteOnce(&g_displayInit,InitDisplayLock,nullptr,nullptr);
        LARGE_INTEGER begin={};if(!g_displayDepth && TrackingActive() && InterlockedCompareExchange(&g_sceneHardware,0,0))QueryPerformanceCounter(&begin);
        EnterCriticalSection(&g_displayMutex);++g_displayDepth;
        if(begin.QuadPart){LARGE_INTEGER end;QueryPerformanceCounter(&end);RecordSurfaceCost(3,end.QuadPart-begin.QuadPart);}
    }
    void EndDisplayLock(){if(g_displayDepth){--g_displayDepth;LeaveCriticalSection(&g_displayMutex);}}
    void CountStockCommand(unsigned kind,bool rejected)
    {if(kind<NativeStockDraws::KindCount && TrackingActive()){++g_commandCounts[kind];if(rejected)++g_commandRejects[kind];}}
    bool SkipStockRectangle(unsigned kind,const DWORD* args)
    {
        // Called on the composing thread after HasCandidate. Use only integer
        // bounds and the packed coverage map before the observer saves FP state.
        // Unknown targets and possible overlaps still use the guarded observer.
#ifdef TADR_MODEL_TEST
        if(!PackedWorldCoverage())return false;
#endif
        __try
        {
            const volatile DWORD* values=args;
            const auto* target=reinterpret_cast<const volatile NativeStockDraws::Target*>(values[1]);
            if(!target)return false;
            const bool copied=g_tracking.copied;
            const int pitch=target->pitch;
            const uintptr_t base=reinterpret_cast<uintptr_t>(copied?g_tracking.display:g_tracking.pixels);
            const uintptr_t pixels=reinterpret_cast<uintptr_t>(target->pixels);
            const unsigned height=copied?g_tracking.displayHeight:g_tracking.placement.height;
            const bool tracked=(!copied || g_tracking.copyFinished) && base && pixels && pitch>0 &&
                pitch==(copied?g_tracking.displayPitch:g_tracking.pitch) && pixels>=base && pixels-base<static_cast<size_t>(pitch)*height;
            if(tracked)
            {
                LONG left,top,right,bottom;
                if(kind==NativeStockDraws::Tile)
                {
                    left=static_cast<LONG>(values[2]);top=static_cast<LONG>(values[3]);
                    if(!NativeStockDraws::Coordinate(left) || !NativeStockDraws::Coordinate(top))return false;
                    right=left+32;bottom=top+32;
                }
                else
                {
                    const auto* rect=reinterpret_cast<const volatile RECT*>(values[2]);
                    if(!rect)return false;
                    left=rect->left;top=rect->top;right=rect->right;bottom=rect->bottom;
                    if(left<-32768 || top<-32768 || right>=32768 || bottom>=32768 || left>right+1 || top>bottom+1)return false;
                    ++right;++bottom;
                }
                const uintptr_t offset=pixels-base;
                const LONG x=static_cast<LONG>(offset%pitch),y=static_cast<LONG>(offset/pitch);
                if(!EmptyOwnership(left+x,top+y,right+x,bottom+y))return false;
            }
            ++g_commandCounts[kind];++g_commandRejects[kind];return true;
        }
        __except(EXCEPTION_EXECUTE_HANDLER){return false;}
    }
    bool SkipStockFont(const DWORD* args)
    {
        if(!HasCandidate() || g_currentCandidate || OwnDirectPiece())return false;
#ifdef TADR_MODEL_TEST
        if(!PackedWorldCoverage())return false;
#endif
        __try
        {
            const volatile DWORD* values=args;
            const uintptr_t pixels=static_cast<uintptr_t>(values[1]);
            const int pitch=static_cast<int>(values[2]);
            const bool copied=g_tracking.copied;
            const uintptr_t base=reinterpret_cast<uintptr_t>(copied?g_tracking.display:g_tracking.pixels);
            const unsigned height=copied?g_tracking.displayHeight:g_tracking.placement.height;
            const bool tracked=(!copied || g_tracking.copyFinished) && base && pixels && pitch>0 &&
                pitch==(copied?g_tracking.displayPitch:g_tracking.pitch) && pixels>=base && pixels-base<static_cast<size_t>(pitch)*height;
            if(tracked)
            {
                if(!NativeStockDraws::Coordinate(values[5]) || !NativeStockDraws::Coordinate(values[6]))return false;
                const BYTE* font=reinterpret_cast<const BYTE*>(values[3]);
                const BYTE* text=reinterpret_cast<const BYTE*>(values[4]);
                if(!font || !text)return false;
                const BYTE firstChar=font[3];
                int width=0;unsigned n=0;
                for(;n<1024 && text[n] && text[n]!=10;++n)
                    if(text[n]>=firstChar)
                    {
                        const WORD offset=*reinterpret_cast<const WORD*>(font+4+(text[n]-firstChar)*2);
                        if(offset)width+=font[offset];
                    }
                if(n==1024 || width>16384)return false;
                const LONG left=static_cast<LONG>(static_cast<int>(values[5]));
                const LONG top=static_cast<LONG>(static_cast<int>(values[6])-static_cast<signed char>(font[2]));
                const uintptr_t offset=pixels-base;
                const LONG ox=static_cast<LONG>(offset%pitch),oy=static_cast<LONG>(offset/pitch);
                if(!EmptyOwnership(left+ox,top+oy,left+width+ox,top+font[0]+oy))return false;
            }
            ++g_commandCounts[NativeStockDraws::Font];++g_commandRejects[NativeStockDraws::Font];return true;
        }
        __except(EXCEPTION_EXECUTE_HANDLER){return false;}
    }
    bool SkipStockPolygon(unsigned kind,const DWORD* args)
    {
        // Pure integer AABB preflight before fxsave/SEH/PolygonBounds/CaptureStockPolygon.
        // Wide/invalid/overlapping polygons keep the full guarded observer.
        if(!HasCandidate() || g_currentCandidate || OwnDirectPiece())return false;
#ifdef TADR_MODEL_TEST
        if(!PackedWorldCoverage())return false;
#endif
        __try
        {
            const volatile DWORD* values=args;
            const auto* target=reinterpret_cast<const volatile NativeStockDraws::Target*>(values[1]);
            if(!target)return false;
            const bool copied=g_tracking.copied;
            const int pitch=target->pitch;
            const uintptr_t base=reinterpret_cast<uintptr_t>(copied?g_tracking.display:g_tracking.pixels);
            const uintptr_t pixels=reinterpret_cast<uintptr_t>(target->pixels);
            const unsigned surfaceWidth=copied?g_tracking.displayWidth:g_tracking.canvasWidth;
            const unsigned surfaceHeight=copied?g_tracking.displayHeight:g_tracking.canvasHeight;
            const bool tracked=(!copied || g_tracking.copyFinished) && base && pixels && pitch>0 &&
                pitch==(copied?g_tracking.displayPitch:g_tracking.pitch) && pixels>=base &&
                pixels-base<static_cast<size_t>(pitch)*surfaceHeight;
            if(!tracked)
            {
                if(!copied || g_tracking.copyFinished){++g_commandCounts[kind];++g_commandRejects[kind];return true;}
                return false;
            }
            const int count=kind==NativeStockDraws::Polygon?static_cast<int>(values[3]):4;
            const volatile LONG* points=reinterpret_cast<const volatile LONG*>(values[kind==NativeStockDraws::Polygon?2:3]);
            if(kind==NativeStockDraws::TexturedQuad && (!values[2] || !points))
            {++g_commandCounts[kind];++g_commandRejects[kind];return true;}
            if(!count){++g_commandCounts[kind];++g_commandRejects[kind];return true;}
            if(count<0 || count>64 || !points)return false;
            LONG minX=points[0],maxX=minX,minY=points[1],maxY=minY;
            if(minX<-16384 || minX>16384 || minY<-16384 || minY>16384)return false;
            for(int i=1;i<count;++i)
            {
                const LONG px=points[i*2],py=points[i*2+1];
                if(px<-16384 || px>16384 || py<-16384 || py>16384)return false;
                if(px<minX)minX=px;else if(px>maxX)maxX=px;
                if(py<minY)minY=py;else if(py>maxY)maxY=py;
            }
            const LONG clipL=target->clip.left,clipT=target->clip.top,clipR=target->clip.right,clipB=target->clip.bottom;
            if(clipL<-32768 || clipT<-32768 || clipR>32767 || clipB>32767)return false;
            const uintptr_t offset=pixels-base;
            const LONG ox=static_cast<LONG>(offset%pitch),oy=static_cast<LONG>(offset/pitch);
            // Conservative +1/-1 pad around span rounding matches PolygonBounds.
            LONG left=(std::max)(minX-1+ox,(std::max)(clipL+ox,0L));
            LONG top=(std::max)(minY-1+oy,(std::max)(clipT+oy,0L));
            LONG right=(std::min)(maxX+2+ox,(std::min)(clipR+1+ox,static_cast<LONG>(surfaceWidth)));
            LONG bottom=(std::min)(maxY+2+oy,(std::min)(clipB+1+oy,static_cast<LONG>(surfaceHeight)));
            if(copied)
            {
                left=(std::max)(left,static_cast<LONG>(g_tracking.copyX));
                top=(std::max)(top,static_cast<LONG>(g_tracking.copyY));
                right=(std::min)(right,static_cast<LONG>(g_tracking.copyX)+static_cast<LONG>(g_tracking.canvasWidth));
                bottom=(std::min)(bottom,static_cast<LONG>(g_tracking.copyY)+static_cast<LONG>(g_tracking.canvasHeight));
            }
            if(left<right && top<bottom && !EmptyOwnership(left,top,right,bottom))return false;
            ++g_commandCounts[kind];++g_commandRejects[kind];return true;
        }
        __except(EXCEPTION_EXECUTE_HANDLER){return false;}
    }
    bool SkipStockLine(const DWORD* args)
    {
        if(!HasCandidate() || g_currentCandidate || OwnDirectPiece())return false;
#ifdef TADR_MODEL_TEST
        if(!PackedWorldCoverage())return false;
#endif
        __try
        {
            const volatile DWORD* values=args;
            const auto* target=reinterpret_cast<const volatile NativeStockDraws::Target*>(values[1]);
            if(!target)return false;
            const bool copied=g_tracking.copied;
            const int pitch=target->pitch;
            const uintptr_t base=reinterpret_cast<uintptr_t>(copied?g_tracking.display:g_tracking.pixels);
            const uintptr_t pixels=reinterpret_cast<uintptr_t>(target->pixels);
            const unsigned surfaceWidth=copied?g_tracking.displayWidth:g_tracking.canvasWidth;
            const unsigned surfaceHeight=copied?g_tracking.displayHeight:g_tracking.canvasHeight;
            const bool tracked=(!copied || g_tracking.copyFinished) && base && pixels && pitch>0 &&
                pitch==(copied?g_tracking.displayPitch:g_tracking.pitch) && pixels>=base &&
                pixels-base<static_cast<size_t>(pitch)*surfaceHeight;
            if(!tracked)
            {
                if(!copied || g_tracking.copyFinished){++g_commandCounts[NativeStockDraws::Line];++g_commandRejects[NativeStockDraws::Line];return true;}
                return false;
            }
            const LONG x0=static_cast<LONG>(static_cast<int>(values[2]));
            const LONG y0=static_cast<LONG>(static_cast<int>(values[3]));
            const LONG x1=static_cast<LONG>(static_cast<int>(values[4]));
            const LONG y1=static_cast<LONG>(static_cast<int>(values[5]));
            if(x0<-16384 || x0>16384 || y0<-16384 || y0>16384 || x1<-16384 || x1>16384 || y1<-16384 || y1>16384)return false;
            const LONG clipL=target->clip.left,clipT=target->clip.top,clipR=target->clip.right,clipB=target->clip.bottom;
            if(clipL<-32768 || clipT<-32768 || clipR>32767 || clipB>32767)return false;
            const uintptr_t offset=pixels-base;
            const LONG ox=static_cast<LONG>(offset%pitch),oy=static_cast<LONG>(offset/pitch);
            LONG left=(std::max)((std::min)(x0,x1)+ox,(std::max)(clipL+ox,0L));
            LONG top=(std::max)((std::min)(y0,y1)+oy,(std::max)(clipT+oy,0L));
            LONG right=(std::min)((std::max)(x0,x1)+1+ox,(std::min)(clipR+1+ox,static_cast<LONG>(surfaceWidth)));
            LONG bottom=(std::min)((std::max)(y0,y1)+1+oy,(std::min)(clipB+1+oy,static_cast<LONG>(surfaceHeight)));
            if(copied)
            {
                left=(std::max)(left,static_cast<LONG>(g_tracking.copyX));
                top=(std::max)(top,static_cast<LONG>(g_tracking.copyY));
                right=(std::min)(right,static_cast<LONG>(g_tracking.copyX)+static_cast<LONG>(g_tracking.canvasWidth));
                bottom=(std::min)(bottom,static_cast<LONG>(g_tracking.copyY)+static_cast<LONG>(g_tracking.canvasHeight));
            }
            if(left<right && top<bottom && !EmptyOwnership(left,top,right,bottom))return false;
            ++g_commandCounts[NativeStockDraws::Line];++g_commandRejects[NativeStockDraws::Line];return true;
        }
        __except(EXCEPTION_EXECUTE_HANDLER){return false;}
    }
    bool FastSkipNonOverlappingGaf(const void* pixels,int pitch,const RECT& clip,int x,int y,unsigned width,unsigned height)
    {
        if(!HasCandidate() || g_retainFrame || g_previewDrawing || g_currentCandidate || g_tracking.subject ||
            OwnDirectPiece())return false;
        const bool copied=g_tracking.copied;
        if(copied && !g_tracking.copyFinished)return false;
#ifdef TADR_MODEL_TEST
        if(!PackedWorldCoverage())return false;
#endif
        const uintptr_t base=reinterpret_cast<uintptr_t>(copied?g_tracking.display:g_tracking.pixels);
        const uintptr_t addr=reinterpret_cast<uintptr_t>(pixels);
        const unsigned surfaceWidth=copied?g_tracking.displayWidth:g_tracking.canvasWidth;
        const unsigned surfaceHeight=copied?g_tracking.displayHeight:g_tracking.canvasHeight;
        const int expectedPitch=copied?g_tracking.displayPitch:g_tracking.pitch;
        const bool tracked=base && pixels && pitch>0 && pitch==expectedPitch && addr>=base &&
            addr-base<static_cast<size_t>(pitch)*surfaceHeight;
        if(!tracked){++producerTiming.fastGafBypasses;return true;}
        if(width>8192 || height>8192 || x<-16384 || x>16384 || y<-16384 || y>16384 ||
            clip.left<-16384 || clip.top<-16384 || clip.right>16384 || clip.bottom>16384)return false;
        const uintptr_t offset=addr-base;
        const LONG ox=static_cast<LONG>(offset%pitch),oy=static_cast<LONG>(offset/pitch);
        LONG left=(std::max)(static_cast<LONG>(x)+ox,(std::max)(clip.left+ox,0L));
        LONG top=(std::max)(static_cast<LONG>(y)+oy,(std::max)(clip.top+oy,0L));
        LONG right=(std::min)(static_cast<LONG>(x)+static_cast<LONG>(width)+ox,(std::min)(clip.right+1+ox,static_cast<LONG>(surfaceWidth)));
        LONG bottom=(std::min)(static_cast<LONG>(y)+static_cast<LONG>(height)+oy,(std::min)(clip.bottom+1+oy,static_cast<LONG>(surfaceHeight)));
        if(copied)
        {
            left=(std::max)(left,static_cast<LONG>(g_tracking.copyX));
            top=(std::max)(top,static_cast<LONG>(g_tracking.copyY));
            right=(std::min)(right,static_cast<LONG>(g_tracking.copyX)+static_cast<LONG>(g_tracking.canvasWidth));
            bottom=(std::min)(bottom,static_cast<LONG>(g_tracking.copyY)+static_cast<LONG>(g_tracking.canvasHeight));
        }
        if(left<right && top<bottom && !EmptyOwnership(left,top,right,bottom))return false;
        ++producerTiming.fastGafBypasses;
        if(!copied && width && height && width<=2048 && height<=2048)
        {
            ++g_stockWorldSprites;
            g_stockWorldPixels+=static_cast<uint64_t>(width)*height;
        }
        return true;
    }
    void RecordEffectBucket(unsigned bucket,LONGLONG ticks)
    {
        if(bucket<producerTiming.effectTotals.size() && ticks>=0 && producerTiming.begin &&
            producerTiming.thread==__readfsdword(0x24))
        {
            producerTiming.effectTotals[bucket]+=ticks;
            ++producerTiming.effectCalls[bucket];
        }
    }
    void MarkEffectsSubPhase(unsigned sub)
    {
        auto& timing=producerTiming;
        if(!timing.begin || timing.thread!=__readfsdword(0x24) || sub>=timing.effectsSubStamps.size())return;
        if(timing.effectsSubStamps[sub])return;
        LARGE_INTEGER now;QueryPerformanceCounter(&now);
        timing.effectsSubStamps[sub]=now.QuadPart;
    }
    bool BatchStockWriteRect(LONG left,LONG top,LONG right,LONG bottom)
    {
        if(!g_stockNano.tiles || !g_stockNano.pixels)return false;
        if(left<0)left=0;
        if(top<0)top=0;
        if(right>static_cast<LONG>(g_stockNano.width))right=static_cast<LONG>(g_stockNano.width);
        if(bottom>static_cast<LONG>(g_stockNano.height))bottom=static_cast<LONG>(g_stockNano.height);
        if(left>=right || top>=bottom)return true;
        if(right-left>512 || bottom-top>128)return false;
        const unsigned tx0=static_cast<unsigned>(left)>>4,tx1=static_cast<unsigned>(right-1)>>4;
        const unsigned ty0=static_cast<unsigned>(top)>>4,ty1=static_cast<unsigned>(bottom-1)>>4;
        for(unsigned ty=ty0;ty<=ty1;++ty)
        {
            const LONG rowStart=static_cast<LONG>(ty<<4);
            const unsigned r0=top>rowStart?static_cast<unsigned>(top-rowStart):0u;
            const unsigned r1=bottom<rowStart+16?static_cast<unsigned>(bottom-rowStart):16u;
            const unsigned tileRow=ty*g_stockNano.columns;
            for(unsigned tx=tx0;tx<=tx1;++tx)
            {
                const LONG colStart=static_cast<LONG>(tx<<4);
                const unsigned c0=left>colStart?static_cast<unsigned>(left-colStart):0u;
                const unsigned c1=right<colStart+16?static_cast<unsigned>(right-colStart):16u;
                if(EmptyOwnership(colStart+static_cast<LONG>(c0),rowStart+static_cast<LONG>(r0),colStart+static_cast<LONG>(c1),rowStart+static_cast<LONG>(r1)))continue;
                auto* tile=StockNanoDirtyTile(tileRow+tx);
                if(!tile)return false;
                const unsigned count=c1-c0;
                const WORD mask=static_cast<WORD>(((count>=16u?0xFFFFu:((1u<<count)-1u))<<c0)&0xFFFFu);
                for(unsigned r=r0;r<r1;++r)tile->rows[r]|=mask;
            }
        }
        return true;
    }
    bool FastObserveFont(const DWORD* args)
    {
        if(!HasCandidate() || g_currentCandidate || OwnDirectPiece())return false;
#ifdef TADR_MODEL_TEST
        if(!PackedWorldCoverage())return false;
#endif
        __try
        {
            const volatile DWORD* values=args;
            const uintptr_t pixels=static_cast<uintptr_t>(values[1]);
            const int pitch=static_cast<int>(values[2]);
            const bool copied=g_tracking.copied;
            const uintptr_t base=reinterpret_cast<uintptr_t>(copied?g_tracking.display:g_tracking.pixels);
            const unsigned height=copied?g_tracking.displayHeight:g_tracking.placement.height;
            const bool tracked=(!copied || g_tracking.copyFinished) && base && pixels && pitch>0 &&
                pitch==(copied?g_tracking.displayPitch:g_tracking.pitch) && pixels>=base && pixels-base<static_cast<size_t>(pitch)*height;
            if(!tracked)
            {
                if(!copied || g_tracking.copyFinished){++g_commandCounts[NativeStockDraws::Font];++g_commandRejects[NativeStockDraws::Font];return true;}
                return false;
            }
            if(!NativeStockDraws::Coordinate(values[5]) || !NativeStockDraws::Coordinate(values[6]))return false;
            const BYTE* font=reinterpret_cast<const BYTE*>(values[3]);
            const BYTE* text=reinterpret_cast<const BYTE*>(values[4]);
            if(!font || !text)return false;
            const BYTE firstChar=font[3];
            int width=0;unsigned n=0;
            for(;n<1024 && text[n] && text[n]!=10;++n)
                if(text[n]>=firstChar)
                {
                    const WORD offset=*reinterpret_cast<const WORD*>(font+4+(text[n]-firstChar)*2);
                    if(offset)width+=font[offset];
                }
            if(n==1024 || width>16384)return false;
            const LONG left=static_cast<LONG>(static_cast<int>(values[5]));
            const LONG top=static_cast<LONG>(static_cast<int>(values[6])-static_cast<signed char>(font[2]));
            const LONG right=left+width;
            const LONG bottom=top+font[0];
            const uintptr_t offset=pixels-base;
            const LONG ox=static_cast<LONG>(offset%pitch),oy=static_cast<LONG>(offset/pitch);
            if(EmptyOwnership(left+ox,top+oy,right+ox,bottom+oy))
            {
                ++g_commandCounts[NativeStockDraws::Font];++g_commandRejects[NativeStockDraws::Font];return true;
            }
            if(!g_allUnits || !g_stockNano.tiles || reinterpret_cast<uintptr_t>(g_stockNano.pixels)!=base || g_stockNano.pitch!=pitch)return false;
            if(left<-32768 || top<-32768 || right>32768 || bottom>32768)return false;
            if(!BatchStockWriteRect(left+ox,top+oy,right+ox,bottom+oy))return false;
            ++g_commandCounts[NativeStockDraws::Font];
            return true;
        }
        __except(EXCEPTION_EXECUTE_HANDLER){return false;}
    }
    void DrawParticleDots(const void* pixels,int pitch,const RECT& clip,const ParticleDot* dots,size_t count)
    {
        if(!pixels || pitch<=0 || !dots || !count)return;
        LONG clipL=clip.left<0?0:clip.left,clipT=clip.top<0?0:clip.top;
        LONG clipR=clip.right,clipB=clip.bottom;
        if(clipL>clipR || clipT>clipB)return;
#if HARDWARE_RENDERER_ENABLE
        // Render 2x2 nanolathe/wake dots natively in Vulkan OverlayPass when a
        // hardware world frame is active, eliminating CPU writes and 2x2 mask
        // cutout holes through GPU structures.
        if(InterlockedCompareExchange(&g_nativeVulkanActive,0,0)!=0 &&
           HasCandidate() && !g_layers.empty() && CanReplaceCPU() &&
           !g_currentCandidate && !OwnDirectPiece() &&
           pixels==g_tracking.pixels && pitch==g_tracking.pitch &&
           g_tracking.canvasWidth>0 && g_tracking.canvasHeight>0)
        {
            LONG gClipR=clipR>=static_cast<LONG>(g_tracking.canvasWidth)?static_cast<LONG>(g_tracking.canvasWidth)-1:clipR;
            LONG gClipB=clipB>=static_cast<LONG>(g_tracking.canvasHeight)?static_cast<LONG>(g_tracking.canvasHeight)-1:clipB;
            if(clipL>gClipR || clipT>gClipB)return;
            struct ClippedDot { LONG l,t,r,b; BYTE color; };
            static std::vector<ClippedDot> clipped;
            static std::vector<unsigned> needed,touched;
            clipped.clear();
            try
            {
                clipped.reserve(count);
                const size_t dotCharge=NativeMaskCharge(2,2);
                const size_t maxRoom=(g_layers.size()+4096<MaxWorldLayers)?(MaxWorldLayers-4096-g_layers.size()):0;
                bool fits=true;
                for(size_t i=0;i<count;++i)
                {
                    LONG l=dots[i].x,t=dots[i].y,r=l+1,b=t+1;
                    if(l<clipL)l=clipL;
                    if(t<clipT)t=clipT;
                    if(r>gClipR)r=gClipR;
                    if(b>gClipB)b=gClipB;
                    if(l>r || t>b)continue;
                    if(clipped.size()>=maxRoom){fits=false;break;}
                    clipped.push_back({l,t,r+1,b+1,dots[i].color});
                }
                if(fits && clipped.empty())return;
                const size_t totalCharge=clipped.size()*dotCharge;
                const Unit* basePtr=CurrentPaletteUnit();
                if(fits && basePtr && g_layerBytes+totalCharge<=64*1024*1024)
                {
                    if(g_stockNano.count)
                    {
                        bool overlapsDirty=false;
                        if(g_stockNano.tiles && g_stockNano.columns && g_stockNano.height)
                        {
                            const unsigned maxTx=g_stockNano.columns-1;
                            const unsigned maxTy=(g_stockNano.height+15)/16-1;
                            for(const auto& d:clipped)
                            {
                                if(d.r<=g_stockNano.dirtyMinX || d.l>=g_stockNano.dirtyMaxX ||
                                   d.b<=g_stockNano.dirtyMinY || d.t>=g_stockNano.dirtyMaxY)continue;
                                const unsigned tx0=(std::min)(static_cast<unsigned>(d.l)>>4,maxTx);
                                const unsigned ty0=(std::min)(static_cast<unsigned>(d.t)>>4,maxTy);
                                const unsigned tx1=(std::min)(static_cast<unsigned>(d.r-1)>>4,maxTx);
                                const unsigned ty1=(std::min)(static_cast<unsigned>(d.b-1)>>4,maxTy);
                                for(unsigned ty=ty0;ty<=ty1 && !overlapsDirty;++ty)
                                    for(unsigned tx=tx0;tx<=tx1;++tx)
                                        if(g_stockNano.tiles[ty*g_stockNano.columns+tx].epoch==g_stockNano.epoch){overlapsDirty=true;break;}
                                if(overlapsDirty)break;
                            }
                        }
                        else overlapsDirty=true;
                        if(overlapsDirty)FlushStockNano();
                    }
                    const Unit& base=*basePtr;
                    std::shared_ptr<const Unit> dotUnits[8];
                    needed.resize(g_layerGrid.size(),0);
                    touched.clear();
                    auto clearTouched=[&]()
                    {
                        for(unsigned cell:touched)needed[cell]=0;
                        touched.clear();
                    };
                    auto visitCells=[&](const RECT& bounds,const auto& visit)
                    {
                        for(LONG y=bounds.top/LayerCellSize();y<=(bounds.bottom-1)/LayerCellSize();++y)
                            for(LONG x=bounds.left/LayerCellSize();x<=(bounds.right-1)/LayerCellSize();++x)
                                visit(size_t(y)*g_gridColumns+x);
                    };
                    for(const auto& d:clipped)
                    {
                        const RECT rect={d.l,d.t,d.r,d.b};
                        visitCells(rect,[&](size_t cell)
                        {
                            if(!needed[cell])touched.push_back(static_cast<unsigned>(cell));
                            ++needed[cell];
                        });
                    }
                    auto reserveAdditional=[](auto& values,size_t extra)
                    {
                        const size_t required=values.size()+extra;
                        if(required>values.capacity())
                            values.reserve((std::max)(required,(std::min)(MaxWorldLayers,static_cast<unsigned>(values.capacity()*2))));
                    };
                    // Pre-create up to 8 SpriteStyles & solid dot sprites before committing.
                    for(const auto& d:clipped)
                    {
                        const unsigned w=static_cast<unsigned>(d.r-d.l);
                        const unsigned h=static_cast<unsigned>(d.b-d.t);
                        const BYTE key=d.color==0?1:0;
                        const unsigned uIdx=((w==2?1u:0u)|(h==2?2u:0u)|(key?4u:0u));
                        if(!dotUnits[uIdx])dotUnits[uIdx]=SpriteStyle(base,w,h,key,false,false,{});
                        SolidDotSprite(w,h,d.color);
                    }
                    reserveAdditional(g_layers,clipped.size());
                    reserveAdditional(g_layerVisits,clipped.size());
                    for(unsigned cell:touched)reserveAdditional(g_layerGrid[cell],needed[cell]);
                    clearTouched();

                    const size_t before=g_layers.size();
                    const bool extend=g_ownershipReady && g_ownershipLayers==before;
                    for(const auto& d:clipped)
                    {
                        const unsigned w=static_cast<unsigned>(d.r-d.l);
                        const unsigned h=static_cast<unsigned>(d.b-d.t);
                        const BYTE key=d.color==0?1:0;
                        const unsigned uIdx=((w==2?1u:0u)|(h==2?2u:0u)|(key?4u:0u));
                        const RECT rect={d.l,d.t,d.r,d.b};
                        Layer layer;
                        layer.rect=rect;
                        layer.unit=dotUnits[uIdx];
                        layer.sprite=SolidDotSprite(w,h,d.color);
                        layer.spriteMode=0;
                        layer.counted=false;
                        layer.cpuSkipped=true;
                        layer.mask.SetRect(w,h,RECT{0,0,static_cast<LONG>(w),static_cast<LONG>(h)});
                        const unsigned index=static_cast<unsigned>(g_layers.size());
                        visitCells(rect,[&](size_t cell){g_layerGrid[cell].push_back(index);});
                        if(extend)SetOwnershipRect(rect,255);
                        UnionRect(&g_tracking.placement.rect,&g_tracking.placement.rect,&rect);
                        g_layers.push_back(std::move(layer));
                        g_layerVisits.push_back(0);
                    }
                    if(extend)g_ownershipLayers=g_layers.size();else IncludeLatestOwnership();
                    g_tracking.placement.valid=true;
                    g_layerBytes+=totalCharge;
                    g_particleSprites+=static_cast<unsigned>(clipped.size());
                    MarkOmittedBase();
                    return;
                }
            }
            catch(...)
            {
                for(unsigned cell:touched)needed[cell]=0;
                touched.clear();
            }
        }
#endif
        BYTE* dst=const_cast<BYTE*>(static_cast<const BYTE*>(pixels));

        const bool trackFast=HasCandidate() && !g_currentCandidate && !OwnDirectPiece() &&
            !g_retainFrame && !g_tracking.copied && g_allUnits &&
            g_stockNano.tiles && g_stockNano.pixels &&
            pixels==g_stockNano.pixels && pitch==g_stockNano.pitch;
        if(trackFast)
        {
            if(clipR>=static_cast<LONG>(g_stockNano.width))clipR=static_cast<LONG>(g_stockNano.width)-1;
            if(clipB>=static_cast<LONG>(g_stockNano.height))clipB=static_cast<LONG>(g_stockNano.height)-1;
            if(clipL>clipR || clipT>clipB)return;
            for(size_t i=0;i<count;++i)
            {
                LONG l=dots[i].x,t=dots[i].y,r=l+1,b=t+1;
                if(l<clipL)l=clipL;
                if(t<clipT)t=clipT;
                if(r>clipR)r=clipR;
                if(b>clipB)b=clipB;
                if(l>r || t>b)continue;
                const BYTE c=dots[i].color;
                BYTE* row=dst+static_cast<size_t>(t)*pitch;
                row[l]=c;row[r]=c;
                if(t!=b){row+=pitch;row[l]=c;row[r]=c;}
                const RECT rect={l,t,r+1,b+1};
                if(!EmptyOwnership(rect))
                {
                    if(!BatchStockWriteRect(l,t,r+1,b+1))ObserveWrite(pixels,pitch,rect);
                }
            }
            return;
        }

        const bool trackSlow=HasCandidate() && !OwnDirectPiece() && TracksPixels(pixels,pitch);
        for(size_t i=0;i<count;++i)
        {
            LONG l=dots[i].x,t=dots[i].y,r=l+1,b=t+1;
            if(l<clipL)l=clipL;
            if(t<clipT)t=clipT;
            if(r>clipR)r=clipR;
            if(b>clipB)b=clipB;
            if(l>r || t>b)continue;
            const BYTE c=dots[i].color;
            BYTE* row=dst+static_cast<size_t>(t)*pitch;
            row[l]=c;row[r]=c;
            if(t!=b){row+=pitch;row[l]=c;row[r]=c;}
            if(trackSlow)ObserveWrite(pixels,pitch,{l,t,r+1,b+1});
        }
    }
    bool FastObserveSolidRect(const DWORD* args)
    {
        if(!HasCandidate() || OwnDirectPiece())return true;
        if(SkipStockRectangle(NativeStockDraws::SolidRect,args))
        {
            ++producerTiming.solidRectCount;++producerTiming.solidRectRejected;
            return true;
        }
        if(g_currentCandidate || !g_allUnits || !g_stockNano.tiles || !g_stockNano.pixels)return false;
        if(g_tracking.copied && !g_tracking.copyFinished)return false;
        __try
        {
            const volatile DWORD* values=args;
            const auto* target=reinterpret_cast<const volatile NativeStockDraws::Target*>(values[1]);
            const auto* rect=reinterpret_cast<const volatile RECT*>(values[2]);
            if(!target || !rect)return false;
            const int tw=target->width,th=target->height,tp=target->pitch;
            if(tw<1 || th<1 || tw>8192 || th>8192 || tp<tw || tp!=g_stockNano.pitch)return false;
            const uintptr_t base=reinterpret_cast<uintptr_t>(g_stockNano.pixels);
            const uintptr_t pixels=reinterpret_cast<uintptr_t>(target->pixels);
            if(!pixels || pixels<base || pixels-base>=static_cast<size_t>(tp)*g_stockNano.height)return false;
            const LONG clipL=target->clip.left,clipT=target->clip.top,clipR=target->clip.right,clipB=target->clip.bottom;
            if(clipL<-32768 || clipT<-32768 || clipR>32767 || clipB>32767)return false;
            LONG left=rect->left,top=rect->top,right=rect->right,bottom=rect->bottom;
            if(left<-16384 || top<-16384 || right>16384 || bottom>16384 || left>right+1 || top>bottom+1)return false;
            ++right;++bottom;
            if(left<clipL)left=clipL;
            if(top<clipT)top=clipT;
            if(right>clipR+1)right=clipR+1;
            if(bottom>clipB+1)bottom=clipB+1;
            if(left>=right || top>=bottom)
            {
                ++g_commandCounts[NativeStockDraws::SolidRect];++g_commandRejects[NativeStockDraws::SolidRect];
                ++producerTiming.solidRectCount;++producerTiming.solidRectRejected;
                return true;
            }
            const uintptr_t offset=pixels-base;
            const LONG ox=static_cast<LONG>(offset%tp),oy=static_cast<LONG>(offset/tp);
            if(!BatchStockWriteRect(left+ox,top+oy,right+ox,bottom+oy))return false;
            ++g_commandCounts[NativeStockDraws::SolidRect];
            ++producerTiming.solidRectCount;++producerTiming.solidRectBatched;
            return true;
        }
        __except(EXCEPTION_EXECUTE_HANDLER){return false;}
    }
    void NoteWholeClip(const char* reason,DWORD detail)
    {
        if(g_frameOmitted)RejectCandidate(reason); // Recover before the unknown writer executes.
        static unsigned count=0;
        if(++count<=8 || count%1000==0)Log("WHOLE-CLIP reason=%s detail=%08lX frame=%u",reason,detail,g_tracking.placement.frame);
    }
    void NoteStockGaf(DWORD caller,DWORD path,unsigned width,unsigned height,bool compressed)
    {
        if(!TrackingActive())return;
        static DWORD callers[32]={},paths[32]={};static unsigned count=0;
        for(unsigned n=0;n<count;++n)if(callers[n]==caller && paths[n]==path)return;
        if(count==32)return;callers[count]=caller;paths[count++]=path;
        Log("STOCK-GAF caller=%08lX path=%08lX size=%ux%u compressed=%u overlapsNative=1",caller,path,width,height,compressed);
    }
    bool MayOverlap(const void* pixels,int pitch,int left,int top,int right,int bottom)
    {
        if(!TracksPixels(pixels,pitch))return false;
        if(left<-32768 || top<-32768 || right>32768 || bottom>32768 || left>right || top>bottom)return true;
        uintptr_t base=reinterpret_cast<uintptr_t>(g_tracking.copied ? g_tracking.display : g_tracking.pixels);
        uintptr_t offset=reinterpret_cast<uintptr_t>(pixels)-base;
        int x=static_cast<int>(offset%pitch),y=static_cast<int>(offset/pitch);
        auto overlaps=[&](const Layer& layer)
        {
            const volatile RECT* box=&layer.rect;LONG ox=0,oy=0;
            if(TightSpriteOwnership() && layer.mask.Compact()){box=&layer.mask.Bounds();ox=layer.rect.left;oy=layer.rect.top;}
            return box->left<box->right && box->top<box->bottom && left+x<box->right+ox && right+x>box->left+ox && top+y<box->bottom+oy && bottom+y>box->top+oy;
        };
        if((g_currentCandidate || !InterlockedCompareExchange(&g_allUnits,0,0)) && overlaps(g_candidate))return true;
        RECT bounds={left+x,top+y,right+x,bottom+y};if(EmptyOwnership(bounds))return false;
        return VisitLayers(bounds,[&](unsigned index){return overlaps(g_layers[index]);});
    }
    void ExternalDisplayWrite(){InterlockedIncrement(&g_displayEpoch);}
    int BackendStatusAt(bool active,DWORD now)
    {
        if(!InterlockedCompareExchange(&g_armed,0,0) || !InterlockedCompareExchange(&g_world,0,0))return -1;
        LONG state=InterlockedCompareExchange(&g_backendMode,0,0);
        if(state==0 && active)
        {
            if(!g_backendProbeStart)g_backendProbeStart=now?now:1;
            else if(now-g_backendProbeStart>=2000){InterlockedCompareExchange(&g_backendMode,-1,0);Log("BACKEND unavailable=no OpenGL presentation context; CPU renderer retained");}
            state=InterlockedCompareExchange(&g_backendMode,0,0);
        }
        return state;
    }
    int BackendStatus(bool active){return BackendStatusAt(active,GetTickCount());}
    bool WorldEnabled(){return InterlockedCompareExchange(&g_armed,0,0) && InterlockedCompareExchange(&g_world,0,0);}
    bool StockRaster(const void* identity)
    {
        return identity && (identity==g_selected || !InterlockedCompareExchange(&g_legacyUnits,0,0)) && InterlockedCompareExchange(&g_armed,0,0) &&
            InterlockedCompareExchange(&g_world,0,0) && InterlockedCompareExchange(&g_sceneHardware,0,0);
    }
    bool IsNativeUnit(const void* identity)
    {
        if(!StockRaster(identity) || InterlockedCompareExchange(&g_worldPercent,0,0)<1)return false;
        bool found=false;AcquireSRWLockShared(&g_mailboxLock);
        if(g_worldFrame)
        {
            if(g_worldFrame->layers.empty())found=g_worldFrame->identity==identity;
            else for(const auto& layer:g_worldFrame->layers)if(layer.identity==identity){found=true;break;}
        }
        ReleaseSRWLockShared(&g_mailboxLock);return found;
    }
    bool TrackingActive(){return g_tracking.active && __readfsdword(0x24)==g_trackingThread && InterlockedCompareExchange(&g_armed,0,0);}
    void UnitCounts(unsigned& native,unsigned& stock)
    {
        unsigned counts=static_cast<unsigned>(InterlockedCompareExchange(&g_presentedCounts,0,0));
        native=InterlockedCompareExchange(&g_sceneHardware,0,0) ? counts&65535u : 0;
        unsigned visible=counts>>16;
        stock=visible>native ? visible-native : 0;
    }
    bool ObservingBlits(){return TrackingActive() && !g_retainFrame;}
    void PresentationStats(double& fps,double& worstMs)
    {
        fps=InterlockedCompareExchange(&g_presentFps10,0,0)/10.0;
        worstMs=InterlockedCompareExchange(&g_worstPresentMs10,0,0)/10.0;
    }
#ifdef TADR_MODEL_TEST
    #include "../../tools/renderer-burst-replay.inl"
    #include "../../tools/renderer-r68-checks.inl"
    int ReplayCpuSprites(const char* path)
    {
        WorldFrame frame;ArchiveMeta meta;if(!ReadSceneArchive(path,frame,meta))return 3;RetailSpriteReference retail;if(!retail)return 3;
        std::unordered_map<const Sprite*,const ArchiveInput*> sources;std::vector<std::shared_ptr<const Sprite>> hold;
        for(const auto& source:meta.sources){sources[source.sprite.get()]=&source;const auto& image=*source.sprite;hold.push_back(OwnSprite(image.width,image.height,image.key,source.compressed?source.encoding.data():image.pixels.data(),source.compressed));}
        std::vector<const Layer*> draws;unsigned modes[3]={};
        for(const auto& layer:frame.layers)if(layer.sprite){if(layer.spriteMode<3)++modes[layer.spriteMode];if(layer.spriteMode==0 && sources.count(layer.sprite.get()) && layer.sprite->pixels.size()>=1024 && layer.sprite->pixels.size()<=1024*1024){const auto& input=*sources.at(layer.sprite.get());auto found=g_spriteSources.find(input.encoding.data());if(!input.compressed || (found!=g_spriteSources.end() && found->second.cpuExact))draws.push_back(&layer);}}
        std::vector<BYTE> canvas(2048*2048,3),reference;InterlockedExchange(&g_armed,1);InterlockedExchange(&g_world,1);g_trackingThread=0;g_tracking.active=false;g_frameOmitted=false;FrameComposing(canvas.data(),2048,2048,2048);g_backendGood=g_sceneHardware=g_allUnits=1;g_forceCPU=0;
        Layer anchor;anchor.unit=frame.layers.front().unit;anchor.rect={};anchor.mask.SetRect(anchor.unit->width,anchor.unit->height,RECT{});g_layers.push_back(anchor);g_layerVisits.push_back(0);ReindexSmokeLayers();g_candidateReady=1;IncludeLatestOwnership();RECT clip={0,0,2047,2047};
        LARGE_INTEGER frequency;QueryPerformanceFrequency(&frequency);unsigned fast=0;
        auto run=[&](bool optimized)
        {
            std::fill(canvas.begin(),canvas.end(),BYTE(3));g_cpuSpriteProfile=CpuSpriteProfile();g_cpuMapBuildRemaining=256*1024;g_cpuSourceBuildRemaining=1024*1024;fast=0;LARGE_INTEGER a,b;QueryPerformanceCounter(&a);
            for(const auto* layer:draws)
            {
                const auto& image=*layer->sprite;const auto& source=*sources.at(&image);const BYTE* data=source.compressed?source.encoding.data():image.pixels.data();
                if(optimized && TryCpuWorldSprite(canvas.data(),2048,clip,0,0,image.width,image.height,data,image.key,source.compressed)){++fast;continue;}
                RECT src={0,0,static_cast<LONG>(image.width-1),static_cast<LONG>(image.height-1)},dst=src;
                if(source.compressed)retail.rle(canvas.data(),2048,&dst,data,&src);
                else {NativeStockDraws::Target in={image.width,image.height,image.width,data},out={2048,2048,2048,canvas.data()};retail.raw(&out,&in,&src,&dst,image.key);}
            }
            QueryPerformanceCounter(&b);return (b.QuadPart-a.QuadPart)*1000.0/frequency.QuadPart;
        };
        run(false);reference=canvas;run(true);bool exact=reference==canvas;std::vector<double> oldTimes,newTimes;
        for(unsigned n=0;n<7;++n){if(n&1){newTimes.push_back(run(true));oldTimes.push_back(run(false));}else{oldTimes.push_back(run(false));newTimes.push_back(run(true));}exact=exact && reference==canvas;}
        std::sort(oldTimes.begin(),oldTimes.end());std::sort(newTimes.begin(),newTimes.end());run(true);exact=exact && reference==canvas;
        printf("Recorded CPU sprite replay R31: sceneFrame=%u keyedSprites=%u blendedSprites=%u lightSprites=%u eligibleKeyedDraws=%u fastDraws=%u retailLeafMedianMs=%.3f currentEntryMedianMs=%.3f exactIndexedPixels=%u samples=7 sameOwnedInputsAndOrder=1 positionsNormalizedToEmptyCpuCanvas=1 originalWrapperAndObserversAbsent=1 warmSources=1 notOriginalStockDrawStream=1 notFullGameTiming=1\n",frame.frame,modes[0],modes[1],modes[2],static_cast<unsigned>(draws.size()),fast,oldTimes[3],newTimes[3],exact);
        g_tracking.active=false;g_candidateReady=false;g_frameOmitted=false;g_worldFrame.reset();g_pendingFrame.reset();RecycleLayers(g_layers);return exact?0:3;
    }
#include "../../tools/ordered-effects-producer-checks.inl"
    bool WriteModelTileFixtures(const WorldFrame& frame)
    {
        const HardwareFrameBridge::Unit* body=nullptr;
        const HardwareFrameBridge::Unit* shadow=nullptr;
        for(const auto& layer:frame.layers)
        {
            if(!layer.draw || !layer.unit || !layer.unit->skinned || layer.lineColor>=0 || layer.sprite || layer.nano>=0 ||
                layer.unit->width>512 || layer.unit->height>512)continue;
            const auto& model=*layer.unit->skinned;
            if(model.shadow && !shadow &&
                std::any_of(model.current.pieces.begin(),model.current.pieces.end(),[](const auto& piece){return (piece.flags&2)!=0;}))
                shadow=layer.unit.get();
            if(!model.shadow && !model.constructing && layer.counted && model.lit &&
                (!body || model.mesh->vertices.size()>body->skinned->mesh->vertices.size()))
                body=layer.unit.get();
        }
        if(!body)return false;
        Api api{};
        if(!Load(api))return false;
        FILE* file=nullptr;
        if(fopen_s(&file,"model-tiles.bin","wb") || !file)return false;
        const unsigned count=5;
        bool good=fwrite("TDRTILE1",1,8,file)==8 && fwrite(&count,sizeof(count),1,file)==1;
        GLuint fbo=0,color=0,depth=0;
        api.GenFramebuffers(1,&fbo);
        glGenTextures(1,&color);
        api.GenRenderbuffers(1,&depth);
        api.BindFramebuffer(FBO,fbo);
        glBindTexture(GL_TEXTURE_2D,color);
        api.BindRenderbuffer(RBO,depth);
        api.FramebufferTexture2D(FBO,COLOR,GL_TEXTURE_2D,color,0);
        api.FramebufferRenderbuffer(FBO,DEPTH,RBO,depth);
        glDrawBuffer(COLOR);
        glReadBuffer(COLOR);
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_LEQUAL);
        glDepthMask(GL_TRUE);
        glClearDepth(1.0);
        glClearColor(0,0,0,0);

        for(unsigned n=0;good && n<count;++n)
        {
            const auto& unit=n==3 && shadow?*shadow:*body;
            GpuModels::Instance instance=*unit.skinned;
            instance.previous.reset();
            instance.motion.reset();
            if(n==2)GpuModels::Construction(instance,.38f,6,154);
            if(n==3 && !shadow)
            {
                instance.shadow=true;
                for(auto& piece:instance.current.pieces)piece.flags|=2;
            }
            ModelOptions::SetCrisp(n==1);
            const unsigned scale=n==0?1:n==4?4:2;
            const unsigned scaleY=n<2?1:2;
            const unsigned width=unit.width*scale,height=unit.height*scaleY;
            glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,width,height,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
            api.RenderbufferStorage(RBO,0x81A6,width,height);
            if(api.CheckFramebufferStatus(FBO)!=0x8CD5){good=false;break;}
            glViewport(0,0,width,height);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            good=GpuModels::Draw(instance,unit.width,unit.height,unit.hotX,unit.hotY,unit.key,unit.heightBias,
                unit.palette,unit.Shade(),{},float(scale),float(scaleY)) &&
                GpuModels::ExportTileInputs(file,instance,unit.width,unit.height,unit.hotX,unit.hotY,unit.key,
                    unit.heightBias,unit.palette,unit.Shade(),scale,scaleY);
            std::vector<BYTE> rgba(static_cast<size_t>(width)*height*4);
            // Model tiles treat the first GL row as the top of the local sprite.
            glReadPixels(0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,rgba.data());
            good=good && glGetError()==GL_NO_ERROR && fwrite(rgba.data(),1,rgba.size(),file)==rgba.size();
        }
        GpuModels::ResetContext(true);
        api.BindFramebuffer(FBO,0);
        api.DeleteFramebuffers(1,&fbo);
        api.DeleteRenderbuffers(1,&depth);
        glDeleteTextures(1,&color);
        return fclose(file)==0 && good;
    }

    int ReplayScene(const char* path,bool r21,bool r22,bool r23,bool r24,bool r25,bool r26,bool r27,bool r28,bool r29,bool r38,bool r39,bool r46)
    {
        WorldFrame frame;ArchiveMeta meta;if(!ReadSceneArchive(path,frame,meta)){printf("Recorded scene: rejected malformed or unsupported archive\n");return 3;}
        WorldFrame compact,coverageFrame,tightFrame;size_t oldAtlasBytes=0,newAtlasBytes=0;
        if(r26 || r27 || r28 || r29){coverageFrame=frame;for(auto& l:coverageFrame.layers){l.mask.TryCompact(l.unit->width,l.unit->height);if(l.cpuSkipped)l.background.clear();}static_cast<Layer&>(coverageFrame)=coverageFrame.layers.front();}
        if(r28 || r29){tightFrame=coverageFrame;for(auto& l:tightFrame.layers)TrimSpriteOwnership(l);static_cast<Layer&>(tightFrame)=tightFrame.layers.front();}
        if(r24){compact=frame;if(!CompactSceneAtlases(compact,oldAtlasBytes,newAtlasBytes))return 3;}
        WNDCLASSA cls={};cls.style=CS_OWNDC;cls.lpfnWndProc=DefWindowProcA;cls.hInstance=GetModuleHandleA(NULL);cls.lpszClassName="TADRRecordedScene";RegisterClassA(&cls);
        HWND window=CreateWindowA(cls.lpszClassName,"",WS_POPUP,0,0,meta.width,meta.height,nullptr,nullptr,cls.hInstance,nullptr);if(!window)return 3;HDC dc=GetDC(window);
        PIXELFORMATDESCRIPTOR pf={};pf.nSize=sizeof(pf);pf.nVersion=1;pf.dwFlags=PFD_DRAW_TO_WINDOW|PFD_SUPPORT_OPENGL;pf.iPixelType=PFD_TYPE_RGBA;pf.cColorBits=32;pf.cDepthBits=24;
        if(!SetPixelFormat(dc,ChoosePixelFormat(dc,&pf),&pf))return 3;HGLRC context=wglCreateContext(dc);if(!context || !wglMakeCurrent(dc,context))return 3;
        Renderer renderer;glViewport(0,0,meta.width,meta.height);std::vector<BYTE> baseline,current;
        if(GetEnvironmentVariableA("TDRAW_EXPORT_MODEL_TILES",nullptr,0))
        {
            const bool exported=WriteModelTileFixtures(frame);
            wglMakeCurrent(nullptr,nullptr);wglDeleteContext(context);ReleaseDC(window,dc);DestroyWindow(window);
            return exported ? 0 : 3;
        }
        g_testExportWorld=GetEnvironmentVariableA("TDRAW_EXPORT_WORLD",nullptr,0)!=0;
        {char fbuf[16]={};g_testScaleFilter=GetEnvironmentVariableA("TDRAW_EXPORT_SCALE_FILTER",fbuf,sizeof(fbuf))?atoi(fbuf):0;}
        if(g_testExportWorld || GetEnvironmentVariableA("TDRAW_EXPORT_INDEXED_BASE",nullptr,0))
        {
            if(fopen_s(&g_testBaseExport,"indexed-base.bin","wb") || !g_testBaseExport)return 3;
            bool exported=true;
            const bool lines=GetEnvironmentVariableA("TDRAW_EXPORT_SELECTION_LINES",nullptr,0)!=0;
            const bool sprites=GetEnvironmentVariableA("TDRAW_EXPORT_SPRITES",nullptr,0)!=0;
            if(g_testExportWorld || lines || sprites)
            {
                g_testNoSpriteAtlas=true;
                const bool disableAa=GetEnvironmentVariableA("TDRAW_EXPORT_SELECTION_NO_AA",nullptr,0)!=0;
                unsigned overlayCount=0;
                for(auto& layer:frame.layers)
                {
                    if(!g_testExportWorld)layer.draw=layer.draw && ((lines && layer.lineColor>=0) || (sprites && layer.sprite));
                    if(!layer.draw)continue;
                    ++overlayCount;
                    if(disableAa && layer.lineColor>=0)
                    {
                        auto unit=std::make_shared<HardwareFrameBridge::Unit>(*layer.unit);
                        unit->rasterScale=unit->rasterScaleY=1;
                        layer.unit=std::move(unit);
                    }
                }
                exported=overlayCount && !fopen_s(&g_testOverlayExport,"overlays.bin","wb") && g_testOverlayExport &&
                    fwrite(g_testExportWorld?"TDRWRLD1":"TDROVLY1",1,8,g_testOverlayExport)==8 &&
                    fwrite(&overlayCount,sizeof(overlayCount),1,g_testOverlayExport)==1;
            }
            if(exported)exported=PresentWorld(renderer,frame);
            if(g_testOverlayExport && fclose(g_testOverlayExport))exported=false;
            if(fclose(g_testBaseExport))exported=false;
            g_testBaseExport=g_testOverlayExport=nullptr;
            g_testExportWorld=false;
            wglMakeCurrent(nullptr,nullptr);wglDeleteContext(context);ReleaseDC(window,dc);DestroyWindow(window);
            return exported ? 0 : 3;
        }
        if(GetEnvironmentVariableA("TDRAW_BENCH_PROVIDER",nullptr,0))
        {
            const auto* vendor=reinterpret_cast<const char*>(glGetString(GL_VENDOR));
            const auto* device=reinterpret_cast<const char*>(glGetString(GL_RENDERER));
            const auto* version=reinterpret_cast<const char*>(glGetString(GL_VERSION));
            printf("PROVIDER vendor=%s device=%s version=%s\n",vendor,device,version);
            if(!Load(renderer.api))return 3;
            auto& api=renderer.api;
            GLuint target=0,colour=0;
            api.GenFramebuffers(1,&target);
            api.BindFramebuffer(FBO,target);
            glGenTextures(1,&colour);
            glBindTexture(GL_TEXTURE_2D,colour);
            glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,meta.width,meta.height,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
            api.FramebufferTexture2D(FBO,COLOR,GL_TEXTURE_2D,colour,0);
            glDrawBuffer(COLOR);glReadBuffer(COLOR);
            if(api.CheckFramebufferStatus(FBO)!=0x8CD5)return 3;
            LARGE_INTEGER frequency;QueryPerformanceFrequency(&frequency);
            std::vector<double> samples;
            for(unsigned n=0;n<96;++n)
            {
                LARGE_INTEGER begin,end;QueryPerformanceCounter(&begin);
                if(!PresentWorld(renderer,frame))return 3;
                glFinish();QueryPerformanceCounter(&end);
                if(n>=24)samples.push_back((end.QuadPart-begin.QuadPart)*1000.0/frequency.QuadPart);
            }
            std::sort(samples.begin(),samples.end());
            printf("PROVIDER SCENE frame=%u subjects=%u layers=%u source=%ux%u output=%ux%u p50ms=%.3f p95ms=%.3f samples=%u completeGpuWork=1 offscreen=1\n",
                frame.frame,frame.subjects,static_cast<unsigned>(frame.layers.size()),frame.width,frame.height,meta.width,meta.height,
                samples[samples.size()/2],samples[samples.size()*95/100],static_cast<unsigned>(samples.size()));
            if(meta.width && meta.height)
            {
                api.BindFramebuffer(FBO,target);
                std::vector<BYTE> rgba(static_cast<size_t>(meta.width)*meta.height*4);
                glReadPixels(0,0,meta.width,meta.height,GL_RGBA,GL_UNSIGNED_BYTE,rgba.data());
                if(glGetError()!=GL_NO_ERROR)return 3;
                FILE* pixels=nullptr;
                if(fopen_s(&pixels,"scene-rgba.bin","wb") || !pixels)return 3;
                const bool written=fwrite(rgba.data(),1,rgba.size(),pixels)==rgba.size();
                fclose(pixels);
                if(!written)return 3;
            }
            glBindTexture(GL_TEXTURE_2D,0);
            api.BindFramebuffer(FBO,0);
            api.DeleteFramebuffers(1,&target);
            glDeleteTextures(1,&colour);
            wglMakeCurrent(NULL,NULL);wglDeleteContext(context);ReleaseDC(window,dc);DestroyWindow(window);
            return 0;
        }
        auto draw=[&](bool old,std::vector<BYTE>* pixels)
        {
            g_testNanoImmediate=old;g_testNoTileCache=r38 && old;g_testByteMasks=r39 && old;
            g_testR29Mode=r29 && old;g_testR28Mode=r28 && old;g_testR27Mode=r27 && old;g_testR26Mode=r26 && old;g_testR24Mode=r24 && old;g_testR23Mode=r23 && old;g_testR22Mode=r22 && old;GpuModels::AllowEffectBatching(!g_testR22Mode);g_testR21Mode=r21 && !r22 && !r23 && !r24 && !r25 && !r26 && !r27 && !r28 && !r29 && !r38 && !r39 && !r46 && old;g_testR20Submission=!r21 && !r22 && !r23 && !r24 && !r25 && !r26 && !r27 && !r28 && !r29 && !r38 && !r39 && !r46 && old;GpuModels::AllowCaptureOptimisations(!r24 || !old);
            if(r24)for(size_t i=0;i<frame.layers.size();++i)compact.layers[i].draw=frame.layers[i].draw;
            if(r26 || r27 || r28 || r29)for(size_t i=0;i<frame.layers.size();++i)coverageFrame.layers[i].draw=frame.layers[i].draw;
            if(r28 || r29)for(size_t i=0;i<frame.layers.size();++i)tightFrame.layers[i].draw=frame.layers[i].draw;
            bool good=PresentWorld(renderer,(r29 || (r28 && !old))?tightFrame:(r28 || r27 || (r26 && !old))?coverageFrame:r24 && !old?compact:frame);
            if(pixels){renderer.api.BindFramebuffer(FBO,renderer.worldFbo);pixels->resize(static_cast<size_t>(meta.width)*meta.height*4);glReadPixels(0,0,meta.width,meta.height,GL_RGBA,GL_UNSIGNED_BYTE,pixels->data());renderer.api.BindFramebuffer(FBO,0);}return good;
        };
        printf("Owned scene inventory: layers=%u models=%u sprites=%u lines=%u nano=%u recoveries=%u modelRecoveryOps=%u overlayOps=%u baseline=%s\n",static_cast<unsigned>(frame.layers.size()),
            static_cast<unsigned>(std::count_if(frame.layers.begin(),frame.layers.end(),[](const Layer& l){return !l.sprite && l.nano<0 && l.lineColor<0;})),
            static_cast<unsigned>(std::count_if(frame.layers.begin(),frame.layers.end(),[](const Layer& l){return !!l.sprite;})),
            static_cast<unsigned>(std::count_if(frame.layers.begin(),frame.layers.end(),[](const Layer& l){return l.lineColor>=0;})),
            static_cast<unsigned>(std::count_if(frame.layers.begin(),frame.layers.end(),[](const Layer& l){return l.nano>=0;})),static_cast<unsigned>(frame.recoveryOps.size()),
            static_cast<unsigned>(std::count_if(frame.recoveryOps.begin(),frame.recoveryOps.end(),[](const RecoveryOp& op){return !op.overlay;})),
            static_cast<unsigned>(std::count_if(frame.recoveryOps.begin(),frame.recoveryOps.end(),[](const RecoveryOp& op){return !!op.overlay;})),r46?"R45Recovery":r39?"R38ByteMasks":r38?"R37CacheOff":r29?"R29":r28?"R28":r27?"R27":r26?"R26":r25?"R25RenderRegression":r24?"R24":r23?"R23":r22?"R22":r21?"R21":"R20Style");
        bool good=draw(true,&baseline) && draw(false,&current);unsigned delta=0;
        for(size_t i=0;i<baseline.size();++i)delta=(std::max)(delta,static_cast<unsigned>(abs(static_cast<int>(baseline[i])-current[i])));
        if(delta>2)
        {
            auto flags=frame.layers;const char* labels[]={"withoutLines","lines","opaqueUnits","cloakedUnits","construction","shadows","weapons","sprites"};
            for(unsigned mode=0;mode<8;++mode)
            {
                for(size_t i=0;i<frame.layers.size();++i)
                {
                    auto& l=frame.layers[i];const auto& original=flags[i];bool model=!l.sprite && l.nano<0 && l.lineColor<0;const auto* instance=l.unit->skinned.get();
                    bool keep=mode==0?l.lineColor<0:mode==1?l.lineColor>=0:mode==2?model && l.counted && l.unit->opacity==1 && !instance->constructing:mode==3?model && l.counted && l.unit->opacity<1:mode==4?model && instance->constructing:mode==5?model && instance->shadow:mode==6?model && l.effect && !instance->shadow:!!l.sprite;
                    l.draw=original.draw && keep;
                }
                draw(true,&baseline);draw(false,&current);unsigned d=0,changed=0;
                for(size_t i=0;i<baseline.size();++i){unsigned n=static_cast<unsigned>(abs(static_cast<int>(baseline[i])-current[i]));d=(std::max)(d,n);if(n>1)++changed;}
                printf("Recorded parity detail: family=%s maxDelta=%u changedChannels=%u\n",labels[mode],d,changed);
                if(mode==1 && changed)
                {
                    unsigned examples=0;
                    for(size_t offset=0;offset<baseline.size() && examples<4;offset+=4)
                    {
                        unsigned max=0;for(unsigned c=0;c<4;++c)max=(std::max)(max,static_cast<unsigned>(abs(static_cast<int>(baseline[offset+c])-current[offset+c])));if(max<=1)continue;
                        unsigned x=static_cast<unsigned>((offset/4)%meta.width),y=static_cast<unsigned>((offset/4)/meta.width);double px=(x+.5)*frame.width/meta.width,py=frame.height-(y+.5)*frame.height/meta.height;
                        printf("LINE-PIXEL output=%u,%u source=%.6f,%.6f old=%u,%u,%u,%u new=%u,%u,%u,%u\n",x,y,px,py,baseline[offset],baseline[offset+1],baseline[offset+2],baseline[offset+3],current[offset],current[offset+1],current[offset+2],current[offset+3]);
                        for(size_t j=0;j<frame.layers.size();++j){const auto& l=frame.layers[j];if(l.draw && l.lineColor>=0 && px>=l.rect.left && px<l.rect.right && py>=l.rect.top && py<l.rect.bottom){unsigned mx=static_cast<unsigned>(px-l.rect.left),my=static_cast<unsigned>(py-l.rect.top);printf("LINE-INPUT index=%u rect=%ld,%ld,%ld,%ld ends=%d,%d,%d,%d mask=%u AA=%u,%u colour=%08lX\n",static_cast<unsigned>(j),l.rect.left,l.rect.top,l.rect.right,l.rect.bottom,l.lineX0,l.lineY0,l.lineX1,l.lineY1,l.mask[my*l.unit->width+mx],l.unit->rasterScale,l.unit->rasterScaleY,LineColorRgba(l));}}
                        ++examples;
                    }
                }
            }
            frame.layers=std::move(flags);draw(true,&baseline);draw(false,&current);
        }
        good=good && delta<=2;LARGE_INTEGER frequency;QueryPerformanceFrequency(&frequency);std::vector<double> oldTimes,newTimes;
        std::array<std::vector<double>,5> oldStages,newStages;
        auto timed=[&](bool old,bool record=false){glFinish();LARGE_INTEGER a,b;QueryPerformanceCounter(&a);good=draw(old,nullptr) && good;glFinish();QueryPerformanceCounter(&b);
            if(record){auto& stages=old?oldStages:newStages;double values[]={renderer.baseCpuMs,renderer.boundsCpuMs,renderer.spritePrepCpuMs,renderer.modelPrepCpuMs,renderer.orderedCpuMs};for(unsigned i=0;i<5;++i)stages[i].push_back(values[i]);}
            return (b.QuadPart-a.QuadPart)*1000.0/frequency.QuadPart;};
        timed(true);timed(false);
        if(r24 || r26 || r27 || r28 || r29 || r38 || r39)
        {
            // Separate immutable mesh sets must not fight the shared64entry
            // merged-VBO cache simply because the comparator alternates them.
            // ABBA blocks warm each policy first, then retain14samples/policy.
            for(bool old:{true,false,false,true}){for(unsigned n=0;n<3;++n)timed(old);for(unsigned n=0;n<7;++n)(old?oldTimes:newTimes).push_back(timed(old,true));}timed(false);if(r38)timed(false);
        }
        else for(unsigned n=0;n<9;++n){oldTimes.push_back(timed(true,true));newTimes.push_back(timed(false,true));}
        std::sort(oldTimes.begin(),oldTimes.end());std::sort(newTimes.begin(),newTimes.end());
        printf("Recorded render: frame=%u layers=%u subjects=%u source=%ux%u output=%ux%u frozenCurrentCobPose=1 parityWithinTwoBytes=%u maxDelta=%u baselineMedianMs=%.3f currentMedianMs=%.3f currentWorstMs=%.3f targetModels=%u chunks=%u combinedDraws=%u selectionQuads=%u instancedDraws=%u instancedModels=%u mergedEffectDraws=%u mergedEffectModels=%u timingSamples=%u warmedAbbaBlocks=%u noGameLaunched=1 renderOnly=1\n",frame.frame,static_cast<unsigned>(frame.layers.size()),frame.subjects,frame.width,frame.height,meta.width,meta.height,delta<=2,delta,oldTimes[oldTimes.size()/2],newTimes[newTimes.size()/2],newTimes.back(),renderer.effectAtlasModels,renderer.modelAtlasChunks,renderer.spriteDraws,renderer.atlasLineQuads,renderer.instancedDraws,renderer.instancedModels,renderer.mergedEffectDraws,renderer.mergedEffectModels,static_cast<unsigned>(oldTimes.size()),r24 || r26 || r27 || r28 || r29 || r38 || r39?1:0);
        if(r38)printf("Recorded tile cache R38: hits=%u misses=%u clears=%u ownedKeyAndWeakIdentityBytes=%u noAdditionalGpuTargets=1 exactEvaluatedInputs=1\n",renderer.tileHits,renderer.tileMisses,renderer.tileClears,static_cast<unsigned>(renderer.tileStampBytes));
        if(r24)
        {
            const char* names[]={"base","bounds","spritePrep","initialModelPrep","orderedComposition"};
            for(unsigned i=0;i<5;++i){auto& a=oldStages[i];auto& b=newStages[i];std::sort(a.begin(),a.end());std::sort(b.begin(),b.end());printf("Recorded CPU stage: name=%s R24MedianMs=%.3f currentMedianMs=%.3f cpuSubmissionOnly=1 gpuCompletionExcluded=1\n",names[i],a[a.size()/2],b[b.size()/2]);}
        }
        if(r22)
        {
            auto original=frame.layers;std::vector<double> oldChanging,newChanging;unsigned oldUploads=0,newUploads=0;
            auto changing=[&](bool old)
            {
                frame.layers=original;
                // Copies happen outside the timer. This measures renderer cache
                // churn for new immutable effect templates, not capture/simulation.
                for(auto& l:frame.layers)if(l.effect && l.unit->skinned && !l.unit->skinned->shadow && l.unit->skinned->current.pieces.size()==1)
                {
                    auto u=std::make_shared<Unit>(*l.unit);auto instance=std::make_shared<GpuModels::Instance>(*u->skinned);
                    instance->mesh=std::make_shared<const GpuModels::Mesh>(*instance->mesh);u->skinned=instance;l.unit=u;
                }
                unsigned uploads=GpuModels::GeometryUploads();double cost=timed(old);unsigned change=GpuModels::GeometryUploads()-uploads;
                if(old)oldUploads+=change;else newUploads+=change;return cost;
            };
            for(unsigned n=0;n<9;++n){if(n&1){newChanging.push_back(changing(false));oldChanging.push_back(changing(true));}else{oldChanging.push_back(changing(true));newChanging.push_back(changing(false));}}
            frame.layers=std::move(original);draw(true,&baseline);draw(false,&current);good=baseline==current && good;std::sort(oldChanging.begin(),oldChanging.end());std::sort(newChanging.begin(),newChanging.end());
            printf("Recorded changing templates: baselineMedianMs=%.3f currentMedianMs=%.3f baselineGeometryUploads=%u currentGeometryUploads=%u samples=9 sourceCopiesOutsideTimer=1 syntheticTemplateRetirement=1 engineCaptureAbsent=1\n",oldChanging[4],newChanging[4],oldUploads,newUploads);
        }
        if(r23)
        {
            bool parity=true;std::vector<double> oldMasks,newMasks,oldCold,newCold;size_t maskBytes=0,sourceBytes=0;unsigned long long expected=0;
            for(const auto& l:frame.layers){maskBytes+=l.mask.size();expected+=static_cast<size_t>(std::count(l.mask.begin(),l.mask.end(),BYTE(255)));}
            for(const auto& source:meta.sources)sourceBytes+=source.sprite->pixels.size();
            auto masks=[&](bool old)
            {
                g_testR23Mode=old;LARGE_INTEGER begin,end;QueryPerformanceCounter(&begin);unsigned long long count=0;
                for(const auto& l:frame.layers)count+=OwnedCoverageCount(l.mask);QueryPerformanceCounter(&end);parity=parity && count==expected;return (end.QuadPart-begin.QuadPart)*1000.0/frequency.QuadPart;
            };
            auto cold=[&](bool old)
            {
                g_spriteSources.clear();g_sourceAge.clear();g_spriteSourceBytes=0;g_sourceDisabled=false;g_spriteAssets.clear();g_spriteIndex.clear();g_spriteAssetBytes=0;g_testNoSpriteSourceCache=false;g_testR23Mode=old;
                LARGE_INTEGER begin,end;QueryPerformanceCounter(&begin);
                for(const auto& source:meta.sources)
                {
                    const auto& image=*source.sprite;auto result=OwnSprite(image.width,image.height,image.key,source.compressed?source.encoding.data():image.pixels.data(),source.compressed);
                    parity=parity && result && result->pixels==image.pixels && EqualRect(&result->visible,&image.visible) && EqualRect(&result->lightVisible,&image.lightVisible);
                }
                QueryPerformanceCounter(&end);return (end.QuadPart-begin.QuadPart)*1000.0/frequency.QuadPart;
            };
            for(unsigned n=0;n<9;++n){if(n&1){newMasks.push_back(masks(false));oldMasks.push_back(masks(true));newCold.push_back(cold(false));oldCold.push_back(cold(true));}else{oldMasks.push_back(masks(true));newMasks.push_back(masks(false));oldCold.push_back(cold(true));newCold.push_back(cold(false));}}
            std::sort(oldMasks.begin(),oldMasks.end());std::sort(newMasks.begin(),newMasks.end());std::sort(oldCold.begin(),oldCold.end());std::sort(newCold.begin(),newCold.end());g_testR23Mode=false;
            printf("Recorded CPU bytes: maskBytes=%u R23MaskScanMedianMs=%.3f currentMaskScanMedianMs=%.3f uniqueSources=%u decodedSourceBytes=%u R23ColdSpriteMedianMs=%.3f currentColdSpriteMedianMs=%.3f exactCountsPixelsAndExtents=%u samples=9 engineCaptureAbsent=1 notFullFrameTiming=1\n",static_cast<unsigned>(maskBytes),oldMasks[4],newMasks[4],static_cast<unsigned>(meta.sources.size()),static_cast<unsigned>(sourceBytes),oldCold[4],newCold[4],parity);good=good && parity;
        }
        if(r24)printf("Recorded atlas storage: R24Bytes=%u currentBytes=%u unchangedFaceCoordinates=1 boundsCacheWeakOwners=1\n",static_cast<unsigned>(oldAtlasBytes),static_cast<unsigned>(newAtlasBytes));
        // Replay owned recovery requests. Engine writers/simulation are absent.
        // Start from fully visible masks, clear each restored region afterward.
        std::vector<BYTE> oldRecoveryPixels;bool recoveryParity=true;const char* recoveryDistribution="recorded";
        auto recovery=[&](bool old,bool profile=false)
        {
            GpuModels::AllowRecoveryFloors(r46 || !old);GpuModels::AllowRecovery46(!r46 || !old,r46);g_testRecovery46Copies=!r46 || !old;
            std::vector<double> layerMs(profile?frame.layers.size():0);std::vector<unsigned> layerCalls(profile?frame.layers.size():0);
            std::vector<BYTE> scene=frame.indices;g_testByteMasks=r39 && old;g_testR29Mode=r29 && old;g_trackingThread=0;InterlockedExchange(&g_armed,1);FrameComposing(scene.data(),frame.width,frame.height,frame.width);
            GpuModels::AllowRecoveryCells(!old || !(r28 || r27 || r26 || r25 || r24 || r23 || r22 || r21));g_testR29Mode=r29 && old;g_testR28Mode=r28 && old;g_layers=r24 && !old?compact.layers:frame.layers;g_candidateReady=1;g_currentCandidate=false;g_testR24Mode=r24 && old;g_testR23Mode=r23 && old;g_testR22Mode=r22 && old;GpuModels::AllowEffectBatching(!g_testR22Mode);g_testR21Mode=r21 && !r22 && !r23 && !r24 && !r25 && !r26 && !r27 && !r28 && !r29 && !r38 && !r39 && !r46 && old;g_testR20Submission=!r21 && !r22 && !r23 && !r24 && !r25 && !r26 && !r27 && !r28 && !r29 && !r38 && !r39 && !r46 && old;GpuModels::AllowRecoveryOptimisations(r22 || r23 || r24 || r25 || r26 || r27 || r28 || r29 || r46 || !old);g_replayLayers.clear();
            for(size_t i=0;i<g_layers.size();++i){auto& layer=g_layers[i];layer.draw=true;if(PackedMasks())layer.mask.SetRect(layer.unit->width,layer.unit->height,RECT{0,0,static_cast<LONG>(layer.unit->width),static_cast<LONG>(layer.unit->height)});else std::fill(layer.mask.begin(),layer.mask.end(),BYTE(255));if(!layer.preview && layer.lineColor<0){layer.softwareMask.clear();layer.softwarePixels.clear();layer.softwareTiles.clear();}if(r28 || r29)TrimSpriteOwnership(layer);g_replayLayers[layer.identity]=i;}
            LARGE_INTEGER a,b;QueryPerformanceCounter(&a);
            for(const auto& op:frame.recoveryOps)
            {
                LARGE_INTEGER opBegin={},opEnd={};if(profile)QueryPerformanceCounter(&opBegin);auto& layer=g_layers[op.layer];if(op.overlay)RestoreOverlay(layer,&op.bounds);else good=ReplaySoftware(layer.identity,nullptr,nullptr,true,&op.bounds) && good;
                if(profile){QueryPerformanceCounter(&opEnd);layerMs[op.layer]+=(opEnd.QuadPart-opBegin.QuadPart)*1000.0/frequency.QuadPart;++layerCalls[op.layer];}
                RECT visible={};if(IntersectRect(&visible,&op.bounds,&layer.rect)){OffsetRect(&visible,-layer.rect.left,-layer.rect.top);layer.mask.Erase(visible,layer.unit->width);}
            }
            QueryPerformanceCounter(&b);
            if(profile)
            {
                std::vector<size_t> order(layerMs.size());double totals[4]={};unsigned calls[4]={};for(size_t n=0;n<order.size();++n){order[n]=n;const auto& l=g_layers[n];unsigned kind=l.sprite?0:l.effect?1:l.lineColor>=0?2:3;totals[kind]+=layerMs[n];calls[kind]+=layerCalls[n];}
                printf("Recovery profile: spriteMs=%.3f spriteCalls=%u effectMs=%.3f effectCalls=%u lineMs=%.3f lineCalls=%u bodyMs=%.3f bodyCalls=%u counterOverheadIncluded=1\n",totals[0],calls[0],totals[1],calls[1],totals[2],calls[2],totals[3],calls[3]);
                std::sort(order.begin(),order.end(),[&](size_t a,size_t b){return layerMs[a]>layerMs[b];});
                for(size_t j=0;j<(std::min)(size_t(10),order.size());++j){size_t n=order[j];const auto& l=g_layers[n];printf("Recovery heavy layer: index=%u kind=%s ms=%.3f calls=%u size=%ux%u vertices=%u bones=%u rasterTiles=%u attachments=%u\n",static_cast<unsigned>(n),l.sprite?"sprite":l.effect?"effect":l.lineColor>=0?"line":"body",layerMs[n],layerCalls[n],l.unit->width,l.unit->height,static_cast<unsigned>(l.unit->skinned->mesh->vertices.size()),static_cast<unsigned>(l.unit->skinned->current.pieces.size()),l.recoveryTiles,static_cast<unsigned>(l.unit->attached.size()));}
            }
            if(profile)
            {
                char reference[160];sprintf_s(reference,"evidence/r22-reference-cpu-%u-%s.bin",frame.frame,recoveryDistribution);FILE* file=nullptr;
                if(GetFileAttributesA(reference)==INVALID_FILE_ATTRIBUTES){if(!fopen_s(&file,reference,"wb") && file){fwrite(scene.data(),1,scene.size(),file);fclose(file);}}
                else if(!fopen_s(&file,reference,"rb") && file){std::vector<BYTE> expected(scene.size());size_t size=fread(expected.data(),1,expected.size(),file);bool exact=size==scene.size() && fgetc(file)==EOF && expected==scene;fclose(file);printf("R21 scalar reference: distribution=%s exactIndexedPixels=%u\n",recoveryDistribution,exact);good=exact && good;}
            }
            if(old)oldRecoveryPixels=scene;else recoveryParity=scene==oldRecoveryPixels && recoveryParity;g_layers.clear();g_replayLayers.clear();g_tracking.active=false;return (b.QuadPart-a.QuadPart)*1000.0/frequency.QuadPart;
        };
        if(!frame.recoveryOps.empty())
        {
            auto measure=[&](const char* label)
            {
                std::vector<double> oldCpu,newCpu;
                if(r46)for(bool old:{true,false,false,true}){for(unsigned n=0;n<2;++n)recovery(old);for(unsigned n=0;n<5;++n)(old?oldCpu:newCpu).push_back(recovery(old));}
                else for(unsigned n=0;n<5;++n){oldCpu.push_back(recovery(true));newCpu.push_back(recovery(false));}
                std::sort(oldCpu.begin(),oldCpu.end());std::sort(newCpu.begin(),newCpu.end());
                printf("Recorded recovery: distribution=%s requests=%u baselineMedianMs=%.3f currentMedianMs=%.3f exactIndexedPixels=%u ownedOnly=1 finalMasksResetAndExcludedPerRequest=1 engineWritersAbsent=1 notCompleteCaptureTime=1\n",label,static_cast<unsigned>(frame.recoveryOps.size()),oldCpu[oldCpu.size()/2],newCpu[newCpu.size()/2],recoveryParity);
            };
            measure("recorded");recovery(true,true);recovery(false,true);
            auto recorded=frame.recoveryOps;
            for(size_t n=0;n<frame.recoveryOps.size();++n)
            {
                auto& op=frame.recoveryOps[n];const auto& layer=frame.layers[op.layer];LONG x=static_cast<LONG>(n*17%layer.unit->width),y=static_cast<LONG>(n*29%layer.unit->height);
                op.bounds={layer.rect.left+x,layer.rect.top+y,layer.rect.left+(std::min)(x+2,static_cast<LONG>(layer.unit->width)),layer.rect.top+y+1};
            }
            recoveryDistribution="syntheticDispersed";measure("syntheticDispersed");recovery(true,true);recovery(false,true);frame.recoveryOps=std::move(recorded);good=recoveryParity && good;
#include "../../tools/scene-opaque-r44-checks.inl"
        }
        if(!meta.sources.empty())
        {
            bool spriteInputsGood=true;
            auto capture=[&](bool old)
            {
                g_testNoSpriteSourceCache=!r21 && !r46 && old;LARGE_INTEGER a,b;QueryPerformanceCounter(&a);
                for(unsigned pass=0;pass<4;++pass)for(const auto& source:meta.sources)
                {const auto& image=*source.sprite;auto result=OwnSprite(image.width,image.height,image.key,source.compressed?source.encoding.data():image.pixels.data(),source.compressed);spriteInputsGood=result && result->pixels==image.pixels && spriteInputsGood;}
                QueryPerformanceCounter(&b);return (b.QuadPart-a.QuadPart)*1000.0/frequency.QuadPart/4;
            };
            capture(true);capture(false);std::vector<double> a,b;for(unsigned n=0;n<7;++n){a.push_back(capture(true));b.push_back(capture(false));}std::sort(a.begin(),a.end());std::sort(b.begin(),b.end());
            printf("Recorded sprite inputs: uniqueSources=%u oldMedianMs=%.3f validatedReuseMedianMs=%.3f exactOwnedPixels=%u originalRleWhenAvailable=1 noEnginePointers=1\n",static_cast<unsigned>(meta.sources.size()),a[3],b[3],spriteInputsGood);good=spriteInputsGood && good;
        }
        g_testNoSpriteSourceCache=false;g_testR29Mode=false;g_testR28Mode=false;g_testR27Mode=false;g_testR26Mode=false;g_testR20Submission=false;g_testR21Mode=false;g_testR22Mode=false;g_testR23Mode=false;g_testR24Mode=false;GpuModels::AllowCaptureOptimisations(true);GpuModels::AllowEffectBatching(true);GpuModels::AllowRecoveryOptimisations(true);GpuModels::AllowRecoveryCells(true);GpuModels::AllowRecovery46(true);g_testRecovery46Copies=true;wglMakeCurrent(nullptr,nullptr);wglDeleteContext(context);ReleaseDC(window,dc);DestroyWindow(window);return good?0:3;
    }
    void __stdcall PaintSolidPolygonFixture(NativeSolidPolygon::Target* target,const LONG* xy,int,BYTE color)
    {
        BYTE* pixels=const_cast<BYTE*>(target->pixels);
        for(LONG y=xy[1];y<xy[5];++y)
            memset(pixels+static_cast<size_t>(y)*target->pitch+xy[0],color,xy[2]-xy[0]);
    }
    int SmokeTest()
    {
        WNDCLASSA cls={};cls.style=CS_OWNDC;cls.lpfnWndProc=DefWindowProcA;cls.hInstance=GetModuleHandleA(NULL);cls.lpszClassName="TADRNativeFrameSmoke";RegisterClassA(&cls);
        HWND window=CreateWindowA(cls.lpszClassName,"",WS_POPUP,0,0,64,64,NULL,NULL,cls.hInstance,NULL);HDC dc=GetDC(window);
        PIXELFORMATDESCRIPTOR pf={};pf.nSize=sizeof(pf);pf.nVersion=1;pf.dwFlags=PFD_DRAW_TO_WINDOW|PFD_SUPPORT_OPENGL;pf.iPixelType=PFD_TYPE_RGBA;pf.cColorBits=32;pf.cDepthBits=24;
        if(!SetPixelFormat(dc,ChoosePixelFormat(dc,&pf),&pf))return 2;
        HGLRC context=wglCreateContext(dc);if(!context || !wglMakeCurrent(dc,context))return 2;
        Renderer renderer;Unit unit;unit.width=unit.height=16;unit.hotX=0;unit.hotY=0;
        reinterpret_cast<BYTE*>(&unit.palette[2])[0]=200;reinterpret_cast<BYTE*>(&unit.palette[2])[1]=80;
        Triangle t={};t.texture=-1;t.index=2;
        t.vertices[0]={2,0,-2,0,0,15};t.vertices[1]={14,0,-2,0,0,15};t.vertices[2]={2,0,-14,0,0,15};unit.triangles.push_back(t);
        glViewport(0,0,16,16);glClearColor(.1f,.2f,.3f,1);glClear(GL_COLOR_BUFFER_BIT);glEnable(GL_SCISSOR_TEST);glScissor(1,2,3,4);glMatrixMode(GL_TEXTURE);
        bool draw=Valid(unit) && Present(renderer,unit,1,false);
        GLint viewport[4],scissor[4],matrix;glGetIntegerv(GL_VIEWPORT,viewport);glGetIntegerv(GL_SCISSOR_BOX,scissor);glGetIntegerv(GL_MATRIX_MODE,&matrix);
        bool restore=wglGetCurrentContext()==context && viewport[2]==16 && scissor[0]==1 && scissor[1]==2 && glIsEnabled(GL_SCISSOR_TEST) && matrix==GL_TEXTURE;
        BYTE pixels[16*16*4]={};glReadPixels(0,0,16,16,GL_RGBA,GL_UNSIGNED_BYTE,pixels); // Explicit diagnostic capture only.
        unsigned p=(11*16+4)*4;bool rgb=pixels[p]==200 && pixels[p+1]==80 && pixels[p+2]==0;
        unsigned below=(2*16+12)*4;rgb=rgb && pixels[below]<30 && pixels[below+2]>70;
        bool aa=false;for(unsigned i=0;i<16*16;++i)if(pixels[i*4]>30 && pixels[i*4]<195 && pixels[i*4+2]>0 && pixels[i*4+2]<75)aa=true;
        auto serial=renderer.serial;bool reuse=Present(renderer,unit,1,false) && renderer.serial==serial;
        unit.triangles[0].index=1;bool alpha=Present(renderer,unit,2,false);
        glReadPixels(0,0,16,16,GL_RGBA,GL_UNSIGNED_BYTE,pixels);alpha=alpha && pixels[p]==200 && pixels[p+1]==80;
        unit.triangles[0].index=0;bool black=Present(renderer,unit,3,false);
        glReadPixels(0,0,16,16,GL_RGBA,GL_UNSIGNED_BYTE,pixels);black=black && pixels[p]==0 && pixels[p+1]==0 && pixels[p+2]==0;
        Unit invalid=unit;invalid.textures.push_back({2,2,1,std::vector<BYTE>(3)});bool admission=!Valid(invalid);
        invalid=unit;invalid.triangles[0].vertices[0].x=HUGE_VALF;admission=admission && !Valid(invalid);
        Unit filtered;filtered.textureDetail=0;filtered.width=filtered.height=16;memcpy(filtered.palette,unit.palette,sizeof(filtered.palette));
        reinterpret_cast<BYTE*>(&filtered.palette[3])[2]=200;
        auto filteredShade=std::make_shared<std::vector<BYTE>>(8192);
        for(int row=0;row<32;++row)for(int i=0;i<256;++i)(*filteredShade)[row*256+i]=static_cast<BYTE>(i);
        (*filteredShade)[15*256+4]=2;(*filteredShade)[15*256+5]=3;
        filtered.shade=filteredShade;
        filtered.textures.push_back({2,1,1,std::vector<BYTE>{4,5}});
        Triangle left={};left.texture=0;left.shaded=true;
        left.vertices[0]={0,0,0,0,.5f,15};left.vertices[1]={16,0,0,1,.5f,15};left.vertices[2]={0,0,-16,0,.5f,15};
        Triangle right=left;right.vertices[0]=left.vertices[1];right.vertices[1]={16,0,-16,1,.5f,15};right.vertices[2]=left.vertices[2];
        filtered.triangles={left,right};
        bool filter=Present(renderer,filtered,4,false);glReadPixels(0,0,16,16,GL_RGBA,GL_UNSIGNED_BYTE,pixels);
        p=(8*16+8)*4;filter=filter && pixels[p]>70 && pixels[p]<130 && pixels[p+2]>70 && pixels[p+2]<130;
        unsigned smoothRed=pixels[(8*16+6)*4];Unit detailed=filtered;detailed.textureDetail=1;
        bool nativeDetail=Present(renderer,detailed,4000000,false);
        glReadPixels(0,0,16,16,GL_RGBA,GL_UNSIGNED_BYTE,pixels);
        nativeDetail=nativeDetail && pixels[(8*16+6)*4]>smoothRed+20 && pixels[(8*16+6)*4+2]<20 && !Equal(filtered,detailed);
        filtered.textures[0].pixels[1]=1;
        glDisable(GL_SCISSOR_TEST);glClearColor(.1f,.2f,.3f,1);glClear(GL_COLOR_BUFFER_BIT);
        bool premultiplied=Present(renderer,filtered,5,false);glReadPixels(0,0,16,16,GL_RGBA,GL_UNSIGNED_BYTE,pixels);
        premultiplied=premultiplied && pixels[p]>70 && pixels[p]<150 && pixels[p+2]>20 && pixels[p+2]<65;
        GLuint bindings[3]={};glGenTextures(3,bindings);
        for(int i=0;i<3;++i){renderer.api.ActiveTexture(TEX0+i);glBindTexture(GL_TEXTURE_2D,bindings[i]);}
        GLuint foreignProgram=Program(renderer.api,"#version 120\n void main(){gl_Position=ftransform();}","#version 120\n void main(){gl_FragColor=vec4(1);}");
        renderer.api.UseProgram(foreignProgram);
        bool bindingsRestored=Present(renderer,filtered,5,false);GLint active,program,binding;
        glGetIntegerv(0x84E0,&active);glGetIntegerv(0x8B8D,&program);
        bindingsRestored=bindingsRestored && active==static_cast<GLint>(TEX0+2) && program==static_cast<GLint>(foreignProgram);
        for(int i=0;i<3;++i){renderer.api.ActiveTexture(TEX0+i);glGetIntegerv(GL_TEXTURE_BINDING_2D,&binding);bindingsRestored=bindingsRestored && binding==static_cast<GLint>(bindings[i]);}
        typedef void (APIENTRY *GenBuffersProc)(GLsizei,GLuint*);
        typedef void (APIENTRY *BufferDataProc)(GLenum,ptrdiff_t,const void*,GLenum);
        auto genBuffers=reinterpret_cast<GenBuffersProc>(Proc("glGenBuffers"));
        auto bufferData=reinterpret_cast<BufferDataProc>(Proc("glBufferData"));
        GLuint unpack=0;genBuffers(1,&unpack);renderer.api.BindBuffer(0x88EC,unpack);bufferData(0x88EC,16,NULL,0x88E0);
        bool unpackRestored=Present(renderer,filtered,6,false);GLint savedUnpack;glGetIntegerv(0x88EF,&savedUnpack);
        unpackRestored=unpackRestored && savedUnpack==static_cast<GLint>(unpack);renderer.api.BindBuffer(0x88EC,0);
        bool querySafe=true;
        if(renderer.queries[0])
        {
            GLuint foreignQuery;renderer.api.GenQueries(1,&foreignQuery);renderer.api.BeginQuery(0x88BF,foreignQuery);
            querySafe=Present(renderer,filtered,6,false);GLint activeQuery;renderer.api.GetQueryiv(0x88BF,0x8865,&activeQuery);
            querySafe=querySafe && activeQuery==static_cast<GLint>(foreignQuery);renderer.api.EndQuery(0x88BF);
        }
        Publish(Unit(filtered));auto capturedSerial=g_serial;Publish(Unit(filtered));
        bool content=g_serial==capturedSerial;
        Unit changed=filtered;changed.triangles[0].vertices[0].x+=1;Publish(std::move(changed));content=content && g_serial==capturedSerial+1;
        changed=filtered;changed.textures[0].pixels[0]^=1;Publish(std::move(changed));content=content && g_serial==capturedSerial+2;
        std::vector<BYTE> pe(1024,0);auto dos=reinterpret_cast<IMAGE_DOS_HEADER*>(pe.data());dos->e_magic=IMAGE_DOS_SIGNATURE;dos->e_lfanew=64;
        auto nt=reinterpret_cast<IMAGE_NT_HEADERS32*>(pe.data()+64);nt->Signature=IMAGE_NT_SIGNATURE;nt->FileHeader.Machine=IMAGE_FILE_MACHINE_I386;
        nt->FileHeader.SizeOfOptionalHeader=sizeof(IMAGE_OPTIONAL_HEADER32);nt->OptionalHeader.NumberOfRvaAndSizes=IMAGE_NUMBEROF_DIRECTORY_ENTRIES;nt->OptionalHeader.Magic=IMAGE_NT_OPTIONAL_HDR32_MAGIC;
        nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT]={400,40};auto d=reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(pe.data()+400);d->Name=500;d->OriginalFirstThunk=540;d->FirstThunk=560;
        strcpy_s(reinterpret_cast<char*>(pe.data()+500),20,"GDI32.dll");*reinterpret_cast<DWORD*>(pe.data()+540)=580;strcpy_s(reinterpret_cast<char*>(pe.data()+582),20,"SwapBuffers");
        bool imports=FindSwapSlot(pe.data(),pe.size())==reinterpret_cast<DWORD*>(pe.data()+560);
        *reinterpret_cast<DWORD*>(pe.data()+540)=1023;imports=imports && !FindSwapSlot(pe.data(),pe.size());
        BYTE framePixels[256]={},otherPixels[256]={};g_selected=framePixels;InterlockedExchange(&g_armed,1);
        FrameComposing(framePixels,16,16,16);BeginSubject(framePixels);RECT clip={0,0,14,14};
        ObserveBlit(framePixels+17,15,15,16,clip,2,3,4,5,0x00459600);
        ObserveBlit(otherPixels,15,15,16,clip,0,0,4,5,0x00459600);
        EndSubject();ObserveBlit(framePixels,16,16,16,clip,5,5,2,2,0x00460000);
        FrameLocked(framePixels,16,16,16);ObserveFrameCopy(framePixels,16,16,16,framePixels,16,16,16,0,0);FramePresented();
        bool placement=g_placement.valid && g_placement.rect.left==3 && g_placement.rect.top==4 &&
            g_placement.rect.right==7 && g_placement.rect.bottom==9 && g_placement.blits==1 &&
            g_placement.later==1 && g_placement.overlaps==1 && !g_tracking.active;
        FrameComposing(framePixels,16,16,16);BeginSubject(framePixels);ObserveBlit(otherPixels,15,15,16,clip,2,3,4,5,0x00459600);
        FrameLocked(framePixels,16,16,16);ObserveFrameCopy(framePixels,16,16,16,framePixels,16,16,16,0,0);FramePresented();
        placement=placement && !g_placement.valid;
        // Retail order: compose in one allocation, then Lock a different one,
        // then copy. Preserve the selected footprint across that late Lock.
        BYTE displayPixels[256]={};
        FrameComposing(framePixels,16,16,16);BeginSubject(framePixels);
        ObserveBlit(framePixels,16,16,16,clip,3,4,4,5,0x00459600);EndSubject();
        FrameLocked(displayPixels,16,16,16);
        ObserveFrameCopy(displayPixels,16,16,16,otherPixels,16,16,16,0,0);
        bool copyBoundary=!g_tracking.copied && g_tracking.placement.valid;
        ObserveFrameCopy(displayPixels,16,16,16,framePixels+15,2,16,16,0,0);
        copyBoundary=copyBoundary && !g_tracking.copied;
        ObserveFrameCopy(displayPixels,16,16,16,framePixels+17,15,15,16,2,-1);FramePresented();
        copyBoundary=copyBoundary && g_placement.valid && g_placement.rect.left==4 && g_placement.rect.top==2 &&
            g_placement.rect.right==8 && g_placement.rect.bottom==7;
        FrameComposing(framePixels,16,16,16);BeginSubject(framePixels);
        ObserveBlit(framePixels,16,16,16,clip,3,4,4,5,0x00459600);EndSubject();FramePresented();
        copyBoundary=copyBoundary && !g_placement.valid; // no matching final copy
        FrameComposing(framePixels,16,16,16);BeginSubject(framePixels);
        ObserveBlit(framePixels,16,16,16,clip,3,4,4,5,0x00459600);EndSubject();
        FrameComposing(framePixels,16,16,16); // intervening no-present composition
        FrameLocked(displayPixels,16,16,16);ObserveFrameCopy(displayPixels,16,16,16,framePixels,16,16,16,0,0);FramePresented();
        copyBoundary=copyBoundary && !g_placement.valid;
        BYTE* scene=static_cast<BYTE*>(VirtualAlloc(nullptr,8192,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));
        BYTE* display=static_cast<BYTE*>(VirtualAlloc(nullptr,8192,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));
        bool ownership=scene && display;
        bool worldOutput=false,worldState=false,framePair=false,conservative=false,sourceAdmission=false,displayPreflight=false;
        if(ownership)
        {
            memset(scene,3,8192);memset(display,3,8192);
            Unit worldUnit=unit;worldUnit.triangles[0].index=2;
            reinterpret_cast<BYTE*>(&worldUnit.palette[3])[2]=200;
            // Non-unit UI pixel, far outside the replacement rectangle.
            scene[400*16+2]=2;
            InterlockedExchange(&g_world,1);InterlockedExchange(&g_sceneHardware,1);g_selected=scene;
            FrameComposing(scene,16,512,16);Publish(Unit(worldUnit));BeginSubject(scene);
            RECT sceneClip={0,0,15,511};ObserveBlit(scene,16,512,16,sceneClip,0,248,16,16,0x004597B0,true);
            // Emulate the stock unit before EndSubject arms ownership.
            for(int y=248;y<264;++y)memset(scene+y*16,2,16);
            EndSubject();
            RECT equalScene={2,260,3,261};ObserveWrite(scene,16,equalScene);
            *reinterpret_cast<volatile BYTE*>(scene+260*16+2)=2; // equal-colour later scene writer, page 1
            FrameLocked(display,16,512,16);ObserveFrameCopy(display,16,512,16,scene,16,512,16,0,0);
            memcpy(display,scene,8192);FrameCopied();
            bool candidate=PrepareFinalFrame();CaptureFinalFrame(display,16,512,16);FramePresented();
            framePair=candidate && g_worldFrame && g_worldFrame->unit && g_worldFrame->unit->triangles[0].index==2 &&
                g_worldFrame->background[0]==3 && g_worldFrame->indices[248*16]==2 &&
                g_worldFrame->mask[2]==255 && g_worldFrame->mask[12*16+2]==0;
            std::shared_ptr<const WorldFrame> frozen=g_worldFrame;
            worldUnit.triangles[0].index=0;Publish(Unit(worldUnit));
            framePair=framePair && frozen && frozen->unit->triangles[0].index==2; // later pose cannot alter this frame
            if(frozen)
            {
                glViewport(0,0,16,512);glEnable(GL_SCISSOR_TEST);glScissor(1,2,3,4);glMatrixMode(GL_TEXTURE);
                renderer.api.UseProgram(foreignProgram);renderer.api.ActiveTexture(TEX0+2);
                worldOutput=PresentWorld(renderer,*frozen);
                glGetIntegerv(GL_VIEWPORT,viewport);glGetIntegerv(GL_SCISSOR_BOX,scissor);glGetIntegerv(GL_MATRIX_MODE,&matrix);
                glGetIntegerv(0x8B8D,&program);glGetIntegerv(0x84E0,&active);
                worldState=worldOutput && viewport[3]==512 && scissor[0]==1 && matrix==GL_TEXTURE &&
                    program==static_cast<GLint>(foreignProgram) && active==static_cast<GLint>(TEX0+2) && glIsEnabled(GL_SCISSOR_TEST);
                // Inspect the private logical FBO, not the small test window.
                renderer.api.BindFramebuffer(FBO,renderer.worldFbo);
                std::vector<BYTE> whole(8192*4);glReadPixels(0,0,16,512,GL_RGBA,GL_UNSIGNED_BYTE,whole.data());
                auto pixel=[&](int x,int topY,int channel){return whole[((511-topY)*16+x)*4+channel];};
                // Removed stock pixels outside GPU geometry expose the original
                // background. Later-written page retains stock unit pixels.
                worldOutput=worldOutput && pixel(15,249,2)==200 && pixel(15,249,0)==0 &&
                    pixel(4,252,0)==200 && pixel(4,252,2)==0 &&
                    pixel(2,260,0)==200 && pixel(2,260,2)==0 && pixel(2,400,0)==200;
                bool worldAA=false;
                for(int y=250;y<256;++y)for(int x=0;x<16;++x)
                    if(pixel(x,y,0)>0 && pixel(x,y,0)<200 && pixel(x,y,2)>0)worldAA=true;
                worldOutput=worldOutput && worldAA;renderer.api.BindFramebuffer(FBO,0);
            }
            if(g_worldFrame)InterlockedExchange(&g_consumedFrame,static_cast<LONG>(g_worldFrame->frame));
            // Display-stage equal-colour writes exclude their precise bounds.
            FrameComposing(scene,16,512,16);worldUnit.triangles[0].index=2;Publish(Unit(worldUnit));BeginSubject(scene);
            ObserveBlit(scene,16,512,16,sceneClip,0,248,16,16,0x004597B0,true);EndSubject();
            FrameLocked(display,16,512,16);ObserveFrameCopy(display,16,512,16,scene,16,512,16,0,0);
            memcpy(display,scene,8192);FrameCopied();
            RECT equalDisplay={2,248,3,249};ObserveDisplayWrite(&equalDisplay);
            *reinterpret_cast<volatile BYTE*>(display+248*16+2)=2;
            candidate=PrepareFinalFrame();CaptureFinalFrame(display,16,512,16);FramePresented();
            conservative=candidate && g_worldFrame && g_worldFrame->mask[2]==0 && g_worldFrame->mask[12*16+2]==255;
            FrameComposing(scene,16,512,16);BeginSubject(scene);
            ObserveBlit(scene,16,512,16,sceneClip,0,248,16,16,0x004597B0,true);
            sourceAdmission=!g_candidateReady; // no certified pose for this frame
            Publish(Unit(worldUnit));
            ObserveBlit(scene,16,512,16,sceneClip,0,248,16,16,0x004597B0,true);
            sourceAdmission=sourceAdmission && !g_candidateReady; // multiple selected blits
            FrameComposing(scene,16,512,16);Publish(Unit(worldUnit));BeginSubject(scene);
            ObserveBlit(scene,16,512,16,sceneClip,0,248,16,16,0x004597B0,true,1,0);
            sourceAdmission=sourceAdmission && !g_candidateReady; // changed hotspot, same dimensions
            FrameComposing(scene,16,512,16);Publish(Unit(worldUnit));BeginSubject(scene);
            ObserveBlit(scene,16,512,16,sceneClip,0,248,16,16,0x004597B0,false);
            sourceAdmission=sourceAdmission && !g_candidateReady; // compressed/special source route
            // An idle engine pose is not rebuilt each frame. Commit-time read
            // validation may certify the unchanged owned packet in a new frame.
            FrameComposing(scene,16,512,16);BeginSubject(scene);RefreshUnit();
            ObserveBlit(scene,16,512,16,sceneClip,0,248,16,16,0x004597B0,true);
            sourceAdmission=sourceAdmission && g_candidateReady && StockRaster(scene) &&
                StockRaster(display) && !IsNativeUnit(display);
            // Reproduce the backend's actual kind of allocation, rather than
            // pretending its display is another VirtualAlloc private buffer.
            struct {BITMAPINFOHEADER header;RGBQUAD palette[256];} dib={};
            dib.header.biSize=sizeof(BITMAPINFOHEADER);dib.header.biWidth=16;
            dib.header.biHeight=-512;dib.header.biPlanes=1;dib.header.biBitCount=8;
            HANDLE mapping=CreateFileMappingA(INVALID_HANDLE_VALUE,nullptr,PAGE_READWRITE,0,8192,nullptr);
            void* dibPixels=nullptr;
            HBITMAP bitmap=CreateDIBSection(dc,reinterpret_cast<BITMAPINFO*>(&dib),DIB_RGB_COLORS,&dibPixels,mapping,0);
            if(mapping && bitmap && dibPixels)
            {
                InterlockedExchange(&g_show,0);
                if(g_worldFrame)InterlockedExchange(&g_consumedFrame,static_cast<LONG>(g_worldFrame->frame));
                FrameComposing(scene,16,512,16);FrameLocked(dibPixels,16,512,16);
                RefreshUnit();BeginSubject(scene);
                ObserveBlit(scene,16,512,16,sceneClip,0,248,16,16,0x004597B0,true);EndSubject();
                ObserveFrameCopy(dibPixels,16,512,16,scene,16,512,16,0,0);
                displayPreflight=!PrepareFinalFrame();
                memcpy(dibPixels,scene,8192);FrameCopied();
                RECT overlay={2,248,3,249};ObserveDisplayWrite(&overlay);
                displayPreflight=displayPreflight && PrepareFinalFrame();
                CaptureFinalFrame(dibPixels,16,512,16);FramePresented();
                displayPreflight=displayPreflight && g_worldFrame && g_worldFrame->mask[2]==0 &&
                    g_worldFrame->mask[3]==255 && !memcmp(dibPixels,scene,8192) && PresentWorld(renderer,*g_worldFrame);

            }
            if(bitmap)DeleteObject(bitmap);if(mapping)CloseHandle(mapping);
        }
        bool cursorSerialization=false;
        {
            LockTest test={CreateEventA(nullptr,TRUE,FALSE,nullptr),CreateEventA(nullptr,TRUE,FALSE,nullptr)};
            BeginDisplayLock();HANDLE worker=CreateThread(nullptr,0,DisplayLockWorker,&test,0,nullptr);
            if(worker)
            {
                bool started=WaitForSingleObject(test.started,1000)==WAIT_OBJECT_0;
                cursorSerialization=started && WaitForSingleObject(test.finished,20)==WAIT_TIMEOUT;
                EndDisplayLock();cursorSerialization=cursorSerialization && WaitForSingleObject(test.finished,1000)==WAIT_OBJECT_0;
                WaitForSingleObject(worker,1000);CloseHandle(worker);
            }
            else EndDisplayLock();
            CloseHandle(test.started);CloseHandle(test.finished);
        }
        bool capturePacing=false;
        if(scene && display && g_worldFrame)
        {
            auto previous=g_worldFrame;
            InterlockedExchange(&g_consumedFrame,0);
            g_selected=scene;
            FrameComposing(scene,16,512,16);
            bool earlyPacing=!WantsUnit("ARMCOM",scene) && g_retainFrame;
            RefreshUnit();BeginSubject(scene);RECT c={0,0,15,511};
            ObserveBlit(scene,16,512,16,c,0,248,16,16,0x004597B0,true);EndSubject();FrameLocked(display,16,512,16);
            earlyPacing=earlyPacing && !HasCandidate();
            ObserveFrameCopy(display,16,512,16,scene,16,512,16,0,0);FrameCopied();CaptureFinalFrame(display,16,512,16);FramePresented();
            capturePacing=earlyPacing && g_worldFrame==previous && g_retainFrame;
            InterlockedExchange(&g_consumedFrame,static_cast<LONG>(previous->frame));
            FrameComposing(scene,16,512,16);
            capturePacing=capturePacing && WantsUnit("ARMCOM",scene) && !g_retainFrame;
            RefreshUnit();BeginSubject(scene);
            ObserveBlit(scene,16,512,16,c,0,248,16,16,0x004597B0,true);EndSubject();FrameLocked(display,16,512,16);
            ObserveFrameCopy(display,16,512,16,scene,16,512,16,0,0);FrameCopied();CaptureFinalFrame(display,16,512,16);FramePresented();
            capturePacing=capturePacing && g_worldFrame && g_worldFrame!=previous && g_worldFrame->frame>previous->frame;
            std::shared_ptr<WorldFrame> slots[3];for(unsigned i=0;i<3;++i)slots[i]=g_framePool[i];
            capturePacing=capturePacing && !AcquireFrameSlot(); // immutable readers exhaust the bounded pool safely
        }
        bool fastGate=false;
        volatile LONG enabled=0;
        BYTE targets[]={0xB8,1,0,0,0,0xC3,0xB8,2,0,0,0,0xC3};
        BYTE* targetCode=static_cast<BYTE*>(VirtualAlloc(nullptr,sizeof(targets),MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE));
        if(targetCode)
        {
            memcpy(targetCode,targets,sizeof(targets));DWORD old;VirtualProtect(targetCode,sizeof(targets),PAGE_EXECUTE_READ,&old);
            BYTE* gate=NativeDrawGate::Create(&enabled,targetCode,targetCode+6);
            if(gate)
            {
                DWORD result=0,flags=0;
                __asm {mov eax,gate}
                __asm {stc}
                __asm {call eax}
                __asm {mov result,eax}
                __asm {pushfd}
                __asm {pop ecx}
                __asm {mov flags,ecx}
                fastGate=result==1 && (flags&1);enabled=1;
                __asm {mov eax,gate}
                __asm {stc}
                __asm {call eax}
                __asm {mov result,eax}
                __asm {pushfd}
                __asm {pop ecx}
                __asm {mov flags,ecx}
                fastGate=fastGate && result==2 && (flags&1);VirtualFree(gate,0,MEM_RELEASE);
            }
            VirtualFree(targetCode,0,MEM_RELEASE);
        }
        bool commands=true,commandFloatingState=false;
        if(scene && display)
        {
            Unit testUnit=unit;testUnit.triangles[0].index=2;
            auto reset=[&](){FrameComposing(scene,16,512,16);Publish(Unit(testUnit));BeginSubject(scene);RECT c={0,0,15,511};ObserveBlit(scene,16,512,16,c,0,248,16,16,0x004597B0,true);EndSubject();};
            NativeStockDraws::Target target={16,512,16,scene,{}, {0,0,15,511},0};
            DWORD args[10]={0,reinterpret_cast<DWORD>(&target),2,250,5,252};
            auto excluded=[&](size_t count){return HasCandidate() && std::count(g_candidate.mask.begin(),g_candidate.mask.end(),BYTE(0))==static_cast<ptrdiff_t>(count);};
            reset();NativeStockDraws::Observe(NativeStockDraws::Line,args);commands=commands && excluded(12);
            RECT rect={2,250,5,252};args[2]=reinterpret_cast<DWORD>(&rect);
            reset();NativeStockDraws::Observe(NativeStockDraws::Rect,args);commands=commands && excluded(12);
            NativeStockDraws::Gaf image={2,3,1,1,1,0,0,0,nullptr,nullptr};args[2]=reinterpret_cast<DWORD>(&image);args[3]=3;args[4]=251;
            reset();NativeStockDraws::Observe(NativeStockDraws::Image,args);commands=commands && excluded(6);
            image.subimages=1;reset();NativeStockDraws::Observe(NativeStockDraws::Image,args);commands=commands && excluded(0);
            image.subimages=0x100;NativeStockDraws::Observe(NativeStockDraws::Image,args);commands=commands && excluded(6);
            args[2]=2;args[3]=250;args[4]=1;reset();NativeStockDraws::Observe(NativeStockDraws::Circle,args);commands=commands && excluded(9);
            NativeStockDraws::Target source={2,3,2,otherPixels,{}, {0,0,1,2},0};args[2]=reinterpret_cast<DWORD>(&source);args[3]=2;args[4]=250;
            reset();NativeStockDraws::Observe(NativeStockDraws::Copy,args);commands=commands && excluded(6);
            args[2]=2;args[3]=250;reset();NativeStockDraws::Observe(NativeStockDraws::Tile,args);commands=commands && excluded(196);
            LONG polygon[]={2,250,5,250,5,252,2,252};
            args[2]=reinterpret_cast<DWORD>(polygon);args[3]=4;
            reset();NativeStockDraws::Observe(NativeStockDraws::Polygon,args);commands=commands && excluded(30);
            args[2]=reinterpret_cast<DWORD>(&image);args[3]=reinterpret_cast<DWORD>(polygon);
            reset();NativeStockDraws::Observe(NativeStockDraws::TexturedQuad,args);commands=commands && excluded(30);
            target.pixels=otherPixels;reset();NativeStockDraws::Observe(NativeStockDraws::TexturedQuad,args);commands=commands && excluded(0);target.pixels=scene;
            args[2]=reinterpret_cast<DWORD>(polygon);args[3]=4097;
            reset();NativeStockDraws::Observe(NativeStockDraws::Polygon,args);commands=commands && !HasCandidate();
            args[3]=4;polygon[0]=LONG_MAX;
            reset();NativeStockDraws::Observe(NativeStockDraws::Polygon,args);commands=commands && excluded(80);polygon[0]=2;
            LONG remote[]={LONG_MAX-20,250,LONG_MAX,250,LONG_MAX,252,LONG_MAX-20,252};args[2]=reinterpret_cast<DWORD>(remote);
            reset();NativeStockDraws::Observe(NativeStockDraws::Polygon,args);commands=commands && excluded(0);
            args[2]=1;reset();NativeStockDraws::Observe(NativeStockDraws::Polygon,args);commands=commands && !HasCandidate();args[2]=reinterpret_cast<DWORD>(polygon);
            reset();NativeStockDraws::Observe(NativeStockDraws::Context,args);commands=commands && excluded(256);
            target.pixels=otherPixels;reset();NativeStockDraws::Observe(NativeStockDraws::Context,args);commands=commands && excluded(0);target.pixels=scene;
            BYTE font[16]={3,0,1,'A',8,0,0,0,4};const char text[]="A";
            DWORD fargs[10]={0,reinterpret_cast<DWORD>(scene),16,reinterpret_cast<DWORD>(font),reinterpret_cast<DWORD>(text),2,251};
            reset();NativeStockDraws::Observe(NativeStockDraws::Font,fargs);commands=commands && excluded(12);
            reset();args[1]=0;NativeStockDraws::Observe(NativeStockDraws::Context,args);commands=commands && !HasCandidate();args[1]=reinterpret_cast<DWORD>(&target);
            reset();FrameLocked(display,16,512,16);ObserveFrameCopy(display,16,512,16,scene,16,512,16,0,0);FrameCopied();
            commands=commands && PrepareFinalFrame();ExternalDisplayWrite();commands=commands && !PrepareFinalFrame();
            reset();args[2]=2;args[3]=250;args[4]=5;args[5]=252;
            __declspec(align(16)) BYTE beforeFP[512]={},afterFP[512]={};DWORD priorCSR=_mm_getcsr();_mm_setcsr(0x3F80);
            __asm {fld1}
            __asm {lea eax,beforeFP}
            __asm {fxsave [eax]}
            NativeStockDraws::PreservedObserve(NativeStockDraws::Line,args);
            __asm {lea eax,afterFP}
            __asm {fxsave [eax]}
            __asm {fstp st(0)}
            _mm_setcsr(priorCSR);commandFloatingState=!memcmp(beforeFP,afterFP,288);
            reset();RECT farRect={0,0,15,20};args[2]=reinterpret_cast<DWORD>(&farRect);
            __asm {lea eax,beforeFP}
            __asm {fxsave [eax]}
            NativeStockDraws::PreservedObserve(NativeStockDraws::Rect,args);
            __asm {lea eax,afterFP}
            __asm {fxsave [eax]}
            commandFloatingState=commandFloatingState && !memcmp(beforeFP,afterFP,288) && excluded(0) && g_commandRejects[NativeStockDraws::Rect]==1;
            // Cursor writes before the complete scene copy have been overwritten.
            reset();ExternalDisplayWrite();FrameLocked(display,16,512,16);ObserveFrameCopy(display,16,512,16,scene,16,512,16,0,0);
            FrameCopied();commands=commands && PrepareFinalFrame();
            reset();args[2]=0x7fffffff;NativeStockDraws::Observe(NativeStockDraws::Tile,args);commands=commands && !HasCandidate();
        }
        Unit depthCase=unit;depthCase.triangles[0].index=2;
        for(auto& v:depthCase.triangles[0].vertices){v.y+=10;v.z-=5;}
        Triangle behind=unit.triangles[0];behind.index=4;depthCase.triangles.push_back(behind);
        reinterpret_cast<BYTE*>(&depthCase.palette[4])[1]=200;
        auto readUnit=[&](int red,int green)
        {
            GLint previous;glGetIntegerv(0x8CA6,&previous);renderer.api.BindFramebuffer(FBO,renderer.fbo);
            BYTE value[4]={};glReadPixels(16,16,1,1,GL_RGBA,GL_UNSIGNED_BYTE,value);renderer.api.BindFramebuffer(FBO,previous);
            return value[0]==red && value[1]==green;
        };
        bool colorOnlyPainter=Present(renderer,depthCase,2000001,false) && readUnit(200,80);
        depthCase.hasHeight=false;
        colorOnlyPainter=colorOnlyPainter && Present(renderer,depthCase,2000002,false) && readUnit(0,200);
        Unit keyedTexture=filtered;keyedTexture.textures[0].key=0;
        keyedTexture.textures[0].pixels.assign(keyedTexture.textures[0].pixels.size(),0);keyedTexture.shade=std::make_shared<const std::vector<BYTE>>(32*256,BYTE(2));
        for(auto& triangle:keyedTexture.triangles){triangle.texture=0;triangle.shaded=true;}
        // Retail polygon textures do not discard the GAF source key. Shading
        // happens first; only the resulting sprite's output key is transparent.
        bool materialKeyAfterShade=Present(renderer,keyedTexture,2000003,false);
        {
            GLint previous;glGetIntegerv(0x8CA6,&previous);renderer.api.BindFramebuffer(FBO,renderer.fbo);
            BYTE value[4]={};glReadPixels(16,16,1,1,GL_RGBA,GL_UNSIGNED_BYTE,value);renderer.api.BindFramebuffer(FBO,previous);
            materialKeyAfterShade=materialKeyAfterShade && value[3]==255;
        }
        bool multiScene=false,multiReuse=false,sharedMaterials=false,multiFloatingState=false,stockReference=false;
        bool faithfulOpaque=false,surfaceDetail=false,sharpenControl=false,pairedCounts=false,boundedEffects=false,displaySkeleton=false,expandedCapture=false;
        if(scene && display)
        {
            g_worldFrame.reset();g_pendingFrame.reset();InterlockedExchange(&g_allUnits,1);
            memset(scene,3,8192);FrameComposing(scene,16,512,16);
            Unit first=unit;first.triangles[0].index=2;first.triangles[0].texture=0;
            first.textures.push_back({2,2,1,std::vector<BYTE>(4,2)});
            reinterpret_cast<BYTE*>(&first.palette[3])[2]=200;reinterpret_cast<BYTE*>(&first.palette[4])[1]=200;
            RECT multiClip={0,0,15,511};
            bool firstAccepted=WantsUnit("ARMWIND",scene);BeginSubject(scene);
            firstAccepted=firstAccepted && !HasCandidate() && !TracksPixels(scene,16) && CanCaptureSubject(scene,16) &&
                !CanCaptureSubject(display,16) && !CanCaptureSubject(scene,15);
            Publish(Unit(first));
            ObserveBlit(scene,16,512,16,multiClip,0,248,16,16,0x004597B0,true);EndSubject();
            for(int y=248;y<264;++y)memset(scene+y*16,2,16);
            Unit second=first;reinterpret_cast<BYTE*>(&second.palette[2])[0]=0;reinterpret_cast<BYTE*>(&second.palette[2])[1]=200;
            bool secondAccepted=WantsUnit("CORSOLAR",display);BeginSubject(display);Publish(std::move(second));
            ObserveBlit(scene,16,512,16,multiClip,0,276,16,16,0x004597B0,true);EndSubject();
            for(int y=276;y<292;++y)memset(scene+y*16,4,16);
            WantsUnit("CORHOVR",window);BeginSubject(window);
            Unit overlap=first;overlap.triangles[0].texture=-1;overlap.triangles[0].index=4;Publish(std::move(overlap));
            ObserveBlit(scene,16,512,16,multiClip,0,260,16,16,0x004597B0,true);EndSubject();
            for(int y=260;y<276;++y)memset(scene+y*16,4,16);
            // A subsequent unsupported stock subject must exclude only its
            // footprint and preserve both earlier admitted unit layers.
            WantsUnit("UNSUPPORTED",framePixels);BeginSubject(framePixels);
            ObserveBlit(scene,16,512,16,multiClip,0,248,1,1,0x004597B0,false);EndSubject();scene[248*16]=0;
            RECT effect={0,276,1,277};ObserveWrite(scene,16,effect);scene[276*16]=0;
            NativeStockDraws::Target effectTarget={16,512,16,scene,{0,0,0},{0,0,15,511},0};
            NativeStockDraws::Gaf compound={0,0,0,0,1,0,1,0,nullptr,nullptr};
            DWORD effectArgs[]={0,reinterpret_cast<DWORD>(&effectTarget),reinterpret_cast<DWORD>(&compound),3,277};
            NativeStockDraws::Observe(NativeStockDraws::Image,effectArgs);
            multiScene=g_layers.size()==3 && g_layers[0].mask[4*16+4]==255 && g_layers[1].mask[2*16+4]==255;
            NativeStockDraws::Gaf child={2,2,0,0,1,0,0,0x100,nullptr,nullptr};effectArgs[2]=reinterpret_cast<DWORD>(&child);
            NativeStockDraws::Observe(NativeStockDraws::Image,effectArgs);
            bool localEffect=multiScene && g_layers[1].mask[2*16+4]==0 && g_layers[0].mask[4*16+4]==255;
            LONG missileHull[]={7,284,9,284,9,286,7,286};
            DWORD polygonArgs[]={0,reinterpret_cast<DWORD>(&effectTarget),reinterpret_cast<DWORD>(missileHull),4,0};
            NativeStockDraws::PreservedObserve(NativeStockDraws::Polygon,polygonArgs);
            boundedEffects=g_layers[1].mask[9*16+8]==0 && g_layers[0].mask[4*16+4]==255 && g_layers[1].mask[4*16+4]==255;
            scene[285*16+8]=0;
            LONG quadHull[]={11,288,13,288,13,290,11,290};
            polygonArgs[2]=reinterpret_cast<DWORD>(&child);polygonArgs[3]=reinterpret_cast<DWORD>(quadHull);
            NativeStockDraws::PreservedObserve(NativeStockDraws::TexturedQuad,polygonArgs);
            boundedEffects=boundedEffects && g_layers[1].mask[13*16+12]==0 && g_layers[0].mask[4*16+4]==255 && g_layers[1].mask[4*16+4]==255;
            NativeStockDraws::Target farTarget={16,512,16,scene,{0,0,0},{0,0,15,511},0};
            RECT farBounds={2,10,8,12};DWORD farArgs[9]={0,reinterpret_cast<DWORD>(&farTarget),reinterpret_cast<DWORD>(&farBounds)};
            __declspec(align(16)) BYTE beforeMulti[512],afterMulti[512];
            __asm {lea eax,beforeMulti}
            __asm {fxsave [eax]}
            NativeStockDraws::PreservedObserve(NativeStockDraws::Rect,farArgs);
            __asm {lea eax,afterMulti}
            __asm {fxsave [eax]}
            multiFloatingState=!memcmp(beforeMulti,afterMulti,288);
            FrameLocked(display,16,512,16);ObserveFrameCopy(display,16,512,16,scene,16,512,16,0,0);
            memcpy(display,scene,8192);FrameCopied();CaptureFinalFrame(display,16,512,16);FramePresented();
            multiScene=localEffect && firstAccepted && secondAccepted && g_worldFrame && g_worldFrame->layers.size()==3 &&
                g_worldFrame->layers[0].mask[0]==0 && g_worldFrame->layers[0].mask[12*16]==0 && g_worldFrame->layers[1].mask[0]==0 && g_worldFrame->indices.size()==8192 && g_worldFrame->subjects==4;
            unsigned uploads=renderer.textureUploads;
            if(multiScene && PresentWorld(renderer,*g_worldFrame))
            {
                GLint previous;glGetIntegerv(0x8CA6,&previous);renderer.api.BindFramebuffer(FBO,renderer.worldFbo);
                BYTE a[4]={},b[4]={},c[4]={},behindPixel[4]={},effectPixel[4]={},missilePixel[4]={};
                glReadPixels(4,512-1-252,1,1,GL_RGBA,GL_UNSIGNED_BYTE,a);
                glReadPixels(4,512-1-280,1,1,GL_RGBA,GL_UNSIGNED_BYTE,b);
                glReadPixels(4,512-1-264,1,1,GL_RGBA,GL_UNSIGNED_BYTE,c);
                glReadPixels(0,512-1-260,1,1,GL_RGBA,GL_UNSIGNED_BYTE,behindPixel);
                glReadPixels(0,512-1-276,1,1,GL_RGBA,GL_UNSIGNED_BYTE,effectPixel);
                glReadPixels(8,512-1-285,1,1,GL_RGBA,GL_UNSIGNED_BYTE,missilePixel);
                renderer.api.BindFramebuffer(FBO,previous);
                multiScene=a[0]==200 && a[1]==80 && b[0]==0 && b[1]==200 && c[0]==0 && c[1]==200 && behindPixel[0]==200 && behindPixel[1]==80 && effectPixel[0]==0 && effectPixel[1]==0;
                boundedEffects=boundedEffects && missilePixel[0]==0 && missilePixel[1]==0 && b[1]==200 && a[0]==200;
                sharedMaterials=renderer.textureUploads-uploads<=1;
                unsigned renders=renderer.unitRenders,afterUploads=renderer.textureUploads;
                multiReuse=PresentWorld(renderer,*g_worldFrame) && renderer.unitRenders==renders && renderer.textureUploads==afterUploads;
                WorldFrame fidelity=*g_worldFrame;
                Unit faithful=*fidelity.layers[0].unit;
                faithful.stockRGBA.assign(16*16*4,0);
                faithful.stockRGBA[(10*16+12)*4+1]=200;faithful.stockRGBA[(10*16+12)*4+3]=255;
                Layer referenceLayer=fidelity.layers[0];referenceLayer.serial=4000001;
                referenceLayer.unit=std::make_shared<const Unit>(std::move(faithful));
                referenceLayer.mask.assign(256,255);referenceLayer.background.assign(256,3);
                fidelity.layers={referenceLayer};static_cast<Layer&>(fidelity)=referenceLayer;
                fidelity.indices.assign(8192,3);++fidelity.frame;
                stockReference=PresentWorld(renderer,fidelity);
                renderer.api.BindFramebuffer(FBO,renderer.worldFbo);
                BYTE plate[4]={},door[4]={};
                glReadPixels(4,512-1-252,1,1,GL_RGBA,GL_UNSIGNED_BYTE,plate);
                glReadPixels(12,512-1-258,1,1,GL_RGBA,GL_UNSIGNED_BYTE,door);
                renderer.api.BindFramebuffer(FBO,previous);
                stockReference=stockReference && plate[0]==0 && plate[2]==200 && door[0]==0 && door[1]==200;
                Unit surface=*referenceLayer.unit;
                surface.stockRGBA.assign(16*16*4,255);
                for(unsigned j=0;j<256;++j)for(unsigned ch=0;ch<3;++ch)surface.stockRGBA[j*4+ch]=30;
                for(unsigned ch=0;ch<3;++ch)surface.stockRGBA[(4*16+4)*4+ch]=120;
                auto sampleSurface=[&](float detail,float strength,unsigned long long serial)
                {
                    surface.textureDetail=detail;surface.sharpen=strength;
                    fidelity.layers[0].unit=std::make_shared<const Unit>(surface);fidelity.layers[0].serial=serial;
                    static_cast<Layer&>(fidelity)=fidelity.layers[0];
                    if(!PresentWorld(renderer,fidelity))return -1;
                    renderer.api.BindFramebuffer(FBO,renderer.worldFbo);BYTE result[4]={};
                    glReadPixels(4,512-1-252,1,1,GL_RGBA,GL_UNSIGNED_BYTE,result);
                    renderer.api.BindFramebuffer(FBO,previous);
                    return result[0]==result[1] && result[1]==result[2] ? static_cast<int>(result[0]) : -1;
                };
                int soft=sampleSurface(0,0,4000002),crisp=sampleSurface(1,0,4000003),sharp=sampleSurface(1,1,4000004);
                faithfulOpaque=crisp==120;surfaceDetail=soft==75 && crisp>soft+20;sharpenControl=sharp==192;
                PresentedCounts(3,4);InterlockedExchange(&g_visibleCount,200);
                unsigned native=0,stock=0;UnitCounts(native,stock);pairedCounts=native==3 && stock==1;
                InterlockedExchange(&g_sceneHardware,0);UnitCounts(native,stock);pairedCounts=pairedCounts && native==0 && stock==4;
                InterlockedExchange(&g_sceneHardware,1);
            }
            InterlockedExchange(&g_allUnits,0);
        }
        printf("Native multi: threeTypesOwnedSingleSnapshotNativeAndStockOcclusionEffects=%u persistentPoseReuse=%u sharedTextureUploads=%u colorOnlyPainterOrder=%u retailMaterialKeyAfterShade=%u spatialRejectFloatingState=%u\n",multiScene,multiReuse,sharedMaterials,colorOnlyPainter,materialKeyAfterShade,multiFloatingState);
        printf("Native fidelity: transparentStockPlateRemovedAndMissingDoorPreserved=%u liveTextureDetail=%u\n",stockReference,nativeDetail);
        if(g_worldFrame && !g_worldFrame->layers.empty())
        {
            auto mesh=std::make_shared<GpuModels::Mesh>();mesh->skeleton.joints.resize(1);mesh->atlasWidth=mesh->atlasHeight=1;mesh->atlas={2};
            UnitPose::Vec3 corners[]={{4,0,0},{4.5f,0,0},{4.5f,0,-12},{4,0,-12}};unsigned order[]={0,1,2,0,2,3};
            for(unsigned corner:order){GpuModels::Vertex v;v.position=corners[corner];v.index=2;mesh->vertices.push_back(v);}
            auto instance=std::make_shared<GpuModels::Instance>();instance->mesh=mesh;instance->current.pieces.resize(1);
            Unit posed=*g_worldFrame->layers[0].unit;posed.skinned=instance;posed.hotX=posed.hotY=0;posed.stockRGBA.clear();posed.stockSurfaces=false;posed.shade.reset();
            WorldFrame finalFrame=*g_worldFrame;Layer layer=finalFrame.layers[0];layer.unit=std::make_shared<const Unit>(std::move(posed));layer.mask.assign(256,255);layer.background.assign(256,3);layer.serial=99999999;
            finalFrame.layers={layer};static_cast<Layer&>(finalFrame)=layer;finalFrame.indices.assign(8192,3);
            glViewport(0,0,64,2048);
            displaySkeleton=PresentWorld(renderer,finalFrame) && renderer.worldWidth==64 && renderer.worldHeight==2048;
            GLint previous;glGetIntegerv(0x8CA6,&previous);renderer.api.BindFramebuffer(FBO,renderer.worldFbo);BYTE value[4]={};
            glReadPixels(16,(512-252)*4,1,1,GL_RGBA,GL_UNSIGNED_BYTE,value);renderer.api.BindFramebuffer(FBO,previous);
            displaySkeleton=displaySkeleton && value[0]>=150;
            unsigned uploaded=GpuModels::GeometryUploads();
            displaySkeleton=displaySkeleton && PresentWorld(renderer,finalFrame) && GpuModels::GeometryUploads()==uploaded;
            glViewport(0,0,16,16);
            Unit expanded=*layer.unit;expanded.width=expanded.height=32;expanded.hotX=expanded.hotY=8;expanded.sourceWidth=expanded.sourceHeight=16;expanded.sourceHotX=expanded.sourceHotY=0;
            std::vector<BYTE> canvasScene(64*128,3);InterlockedExchange(&g_world,1);InterlockedExchange(&g_sceneHardware,1);InterlockedExchange(&g_allUnits,0);
            FrameComposing(canvasScene.data(),64,128,64);g_selected=canvasScene.data();BeginSubject(canvasScene.data());
            expandedCapture=Publish(std::move(expanded));RECT canvasClip={16,0,63,127};
            // A patterned terrain exposes displacement and differing filtering
            // that a uniform background cannot. Emulate the final stock sprite.
            for(unsigned y=0;y<128;++y)for(unsigned x=0;x<64;++x)canvasScene[y*64+x]=((x+y)&1)?3:4;
            ObserveBlit(canvasScene.data(),64,128,64,canvasClip,20,40,16,16,0x004597B0,true,0,0,1);
            expandedCapture=expandedCapture && g_currentCandidate && g_candidate.rect.left==12 && g_candidate.rect.top==32 && g_candidate.rect.right==44 && g_candidate.rect.bottom==64 && g_candidate.mask.size()==1024 && g_candidate.mask[0]==0 && g_candidate.mask[4]==255;
            for(unsigned y=40;y<56;++y)for(unsigned x=20;x<36;++x)canvasScene[y*64+x]=2;
            // The actual nanospray helper (00473A00 -> 004BF6F0 -> 004CCDEA)
            // writes an inclusive 2x2 solid rectangle through this observed ABI.
            NativeStockDraws::Target nanoTarget={};nanoTarget.width=64;nanoTarget.height=128;nanoTarget.pitch=64;nanoTarget.pixels=canvasScene.data();nanoTarget.clip=canvasClip;
            RECT ownPiece={20,40,22,42};ObserveWrite(canvasScene.data(),64,ownPiece);
            expandedCapture=expandedCapture && g_candidate.mask[8*32+8]==255;
            EndSubject();
            RECT nano={20,40,21,41};DWORD nanoArgs[]={0,reinterpret_cast<DWORD>(&nanoTarget),reinterpret_cast<DWORD>(&nano),2};
            NativeStockDraws::Observe(NativeStockDraws::Rect,nanoArgs);
            expandedCapture=expandedCapture && g_candidate.mask[8*32+8]==0 && g_candidate.mask[9*32+9]==0 && g_candidate.mask[8*32+10]==255;
            std::vector<BYTE> canvasDisplay=canvasScene;
            FrameLocked(canvasDisplay.data(),64,128,64);ObserveFrameCopy(canvasDisplay.data(),64,128,64,canvasScene.data(),64,128,64,0,0);FrameCopied();
            InterlockedExchange(&g_consumedFrame,g_worldFrame?g_worldFrame->frame:0);
            CaptureFinalFrame(canvasDisplay.data(),64,128,64);FramePresented();
            expandedCapture=expandedCapture && g_worldFrame && g_worldFrame->backgroundPrepared && g_worldFrame->rect.left==12 && g_worldFrame->rect.top==32 && g_worldFrame->rect.right==44 && g_worldFrame->rect.bottom==64 &&
                g_worldFrame->indices[40*64+20]==2 && g_worldFrame->indices[40*64+22]==4 && canvasDisplay[40*64+22]==2;
            if(expandedCapture)
            {
                WorldFrame baseline=*g_worldFrame;baseline.mask.assign(1024,0);baseline.frame+=100000;
                glViewport(0,0,96,192);expandedCapture=PresentWorld(renderer,baseline);
                renderer.api.BindFramebuffer(FBO,renderer.worldFbo);std::vector<BYTE> expected(96*192*4),actual(expected.size());
                glReadPixels(0,0,96,192,GL_RGBA,GL_UNSIGNED_BYTE,expected.data());renderer.api.BindFramebuffer(FBO,0);
                expandedCapture=expandedCapture && PresentWorld(renderer,*g_worldFrame);
                renderer.api.BindFramebuffer(FBO,renderer.worldFbo);glReadPixels(0,0,96,192,GL_RGBA,GL_UNSIGNED_BYTE,actual.data());renderer.api.BindFramebuffer(FBO,0);
                // Outside the narrow test model, restored terrain and the equal-
                // colour nano writer must match the complete-frame scale exactly.
                for(int y=0;y<192;++y)for(int x=0;x<96;++x)
                    if(x<33 || x>42 || y<109 || y>139)
                        expandedCapture=expandedCapture && !memcmp(&expected[(y*96+x)*4],&actual[(y*96+x)*4],4);
                glViewport(0,0,16,16);
            }
        }
        bool skeletalArmy=false,scratchReuse=false;
        {
            auto mesh=std::make_shared<GpuModels::Mesh>();mesh->skeleton.joints.resize(2);mesh->skeleton.joints[1].parent=0;mesh->atlasWidth=mesh->atlasHeight=1;mesh->atlas={1};
            unsigned order[]={0,1,2,0,2,3};
            for(unsigned piece=0;piece<2;++piece)
            {
                float pieceLeft=piece?8.f:1.f,pieceRight=piece?12.f:6.f;
                UnitPose::Vec3 corners[]={{pieceLeft,0,-1},{pieceRight,0,-1},{pieceRight,0,-6},{pieceLeft,0,-6}};
                for(unsigned corner:order){GpuModels::Vertex v;v.position=corners[corner];v.piece=static_cast<float>(piece);v.index=piece?4.f:2.f;mesh->vertices.push_back(v);}
            }
            auto otherMesh=std::make_shared<GpuModels::Mesh>(*mesh);for(auto& v:otherMesh->vertices)if(v.piece==0)v.index=5;
            Unit army=unit;army.skinned=std::make_shared<GpuModels::Instance>();army.stockSurfaces=false;army.triangles.clear();army.hotX=army.hotY=0;
            army.sourceWidth=army.sourceHeight=16;army.width=19;army.height=21;
            reinterpret_cast<BYTE*>(&army.palette[3])[2]=200;reinterpret_cast<BYTE*>(&army.palette[4])[1]=200;
            reinterpret_cast<BYTE*>(&army.palette[5])[0]=200;reinterpret_cast<BYTE*>(&army.palette[5])[1]=200;
            GpuModels::Instance a;a.mesh=mesh;a.current.pieces.resize(2);
            GpuModels::Instance b=a;b.mesh=otherMesh;b.current.pieces[1].flags=0;
            std::vector<BYTE> sceneArmy(64*64),displayArmy(64*64);RECT armyClip={0,0,63,63};int identities[3]={};
            auto captureArmy=[&]()
            {
                g_worldFrame.reset();g_pendingFrame.reset();InterlockedExchange(&g_allUnits,1);InterlockedExchange(&g_sceneHardware,1);InterlockedExchange(&g_world,1);
                std::fill(sceneArmy.begin(),sceneArmy.end(),BYTE(3));FrameComposing(sceneArmy.data(),64,64,64);
                auto subject=[&](const char* type,int index,int x,const GpuModels::Instance& pose)
                {
                    bool accepted=WantsUnit(type,&identities[index]);BeginSubject(&identities[index]);
                    Unit packet=army;packet.skinned=std::make_shared<const GpuModels::Instance>(pose);
                    accepted=Publish(std::move(packet)) && accepted;
                    ObserveBlit(sceneArmy.data(),64,64,64,armyClip,x,10,16,16,0x004597B0,true);
                    for(int y=10;y<26;++y)memset(sceneArmy.data()+y*64+x,2,16);EndSubject();return accepted;
                };
                bool accepted=subject("ARMAAP",0,4,a) && subject("ARMRAD",1,8,b);
                // A stock missile/nano write over both admitted layers must be
                // preserved without dropping either model or the whole frame.
                RECT effect={12,12,14,14};ObserveWrite(sceneArmy.data(),64,effect);for(int y=12;y<14;++y)for(int x=12;x<14;++x)sceneArmy[y*64+x]=0;
                bool independent=g_layers.size()==2 && g_layers[0].mask[4*army.width+11]==255 && g_layers[0].mask[2*army.width+8]==0 && g_layers[1].mask[2*army.width+4]==0;
                FrameLocked(displayArmy.data(),64,64,64);ObserveFrameCopy(displayArmy.data(),64,64,64,sceneArmy.data(),64,64,64,0,0);
                memcpy(displayArmy.data(),sceneArmy.data(),sceneArmy.size());FrameCopied();CaptureFinalFrame(displayArmy.data(),64,64,64);FramePresented();
                if(!accepted || !independent || !g_worldFrame)printf("ARMY-TEST capture accepted=%u independent=%u frame=%u layers=%u\n",accepted,independent,!!g_worldFrame,static_cast<unsigned>(g_layers.size()));
                return accepted && independent && g_worldFrame && g_worldFrame->backgroundPrepared && g_worldFrame->layers.size()==2 && g_worldFrame->indices[24*64+12]==3 && displayArmy[24*64+12]==2;
            };
            glViewport(0,0,128,128);
            auto sampleArmy=[&](int x,int y,int red,int green,int blue)
            {
                renderer.api.BindFramebuffer(FBO,renderer.worldFbo);BYTE value[4]={};glReadPixels(x*2+1,(63-y)*2+1,1,1,GL_RGBA,GL_UNSIGNED_BYTE,value);renderer.api.BindFramebuffer(FBO,0);
                if(abs(value[0]-red)>1 || abs(value[1]-green)>1 || abs(value[2]-blue)>1)printf("ARMY-TEST pixel=%d,%d actual=%u,%u,%u expected=%d,%d,%d\n",x,y,value[0],value[1],value[2],red,green,blue);
                return abs(value[0]-red)<=1 && abs(value[1]-green)<=1 && abs(value[2]-blue)<=1;
            };
            skeletalArmy=captureArmy();BYTE expectedEffect[4]={};
            if(skeletalArmy)
            {
                // Compare the protected effect to the real complete-frame
                // scaler, which filters its stock pixel edges too.
                WorldFrame stock=*g_worldFrame;stock.frame+=100000;
                for(auto& layer:stock.layers)std::fill(layer.mask.begin(),layer.mask.end(),BYTE(0));
                skeletalArmy=PresentWorld(renderer,stock);
                renderer.api.BindFramebuffer(FBO,renderer.worldFbo);glReadPixels(25,103,1,1,GL_RGBA,GL_UNSIGNED_BYTE,expectedEffect);renderer.api.BindFramebuffer(FBO,0);
            }
            skeletalArmy=skeletalArmy && PresentWorld(renderer,*g_worldFrame) && sampleArmy(6,14,200,80,0) && sampleArmy(10,14,200,200,0) && sampleArmy(15,14,0,200,0) && sampleArmy(18,14,0,0,200) && sampleArmy(12,24,0,0,200) && sampleArmy(12,12,expectedEffect[0],expectedEffect[1],expectedEffect[2]);
            unsigned uploads=GpuModels::GeometryUploads();b.current.pieces[1].flags=1;b.current.pieces[1].move[0]=4*65536;
            skeletalArmy=skeletalArmy && captureArmy() && PresentWorld(renderer,*g_worldFrame) && sampleArmy(21,14,0,200,0) && GpuModels::GeometryUploads()==uploads;
            // A later second draw revokes tentative admission. Exclude its
            // complete footprint from an older native layer, not just draw two.
            g_worldFrame.reset();FrameComposing(sceneArmy.data(),64,64,64);g_selected=&identities[0];BeginSubject(g_selected);Unit packet=army;packet.skinned=std::make_shared<const GpuModels::Instance>(a);Publish(Unit(packet));
            ObserveBlit(sceneArmy.data(),64,64,64,armyClip,4,10,16,16,0x004597B0,true);EndSubject();
            g_selected=&identities[2];BeginSubject(g_selected);Publish(std::move(packet));ObserveBlit(sceneArmy.data(),64,64,64,armyClip,8,10,16,16,0x004597B0,true);
            ObserveBlit(sceneArmy.data(),64,64,64,armyClip,6,12,1,1,0x004597B0,false);EndSubject();
            skeletalArmy=skeletalArmy && g_layers.size()==1 && !g_currentCandidate && g_layers[0].mask[2*army.width+2]==0 && g_layers[0].mask[4]==0 && g_layers[0].mask[1]==255;
            {
                State scratchState(renderer.api);size_t oldCount=renderer.images.size();int subjects[80]={};bool good=true;
                auto pass=[&]()
                {
                    for(unsigned n=0;n<80;++n)
                    {
                        Unit value=army;value.skinned=std::make_shared<const GpuModels::Instance>(a);value.width=17+n;value.height=17+n%70;
                        Layer layer;layer.identity=&subjects[n];layer.unit=std::make_shared<const Unit>(std::move(value));layer.serial=9000000+n;
                        auto image=LayerImage(renderer,layer,scratchState,true);unsigned bucket=(std::max)(layer.unit->width,layer.unit->height)>64?1:0;
                        good=good && image==&renderer.skeletalScratch[bucket];
                    }
                };
                unsigned allocations=renderer.scratchAllocations;pass();unsigned warm=renderer.scratchAllocations;pass();
                scratchReuse=good && renderer.images.size()==oldCount && warm-allocations<=8 && renderer.scratchAllocations==warm && renderer.skeletalScratch[1].width==128 && renderer.skeletalScratch[1].height==128;
            }
            InterlockedExchange(&g_allUnits,0);glViewport(0,0,16,16);
        }
        bool factoryGroup=false;
        {
            auto mesh=std::make_shared<GpuModels::Mesh>();mesh->skeleton.joints.resize(1);mesh->atlasWidth=mesh->atlasHeight=1;mesh->atlas={1};
            UnitPose::Vec3 points[]={{2,0,-2},{10,0,-2},{10,0,-10},{2,0,-10}};unsigned order[]={0,1,2,0,2,3};
            for(unsigned at=0;at<6;++at){GpuModels::Vertex v;v.position=points[order[at]];v.index=2;mesh->vertices.push_back(v);}
            auto childMesh=std::make_shared<GpuModels::Mesh>(*mesh);for(auto& v:childMesh->vertices)v.index=5;
            GpuModels::Instance parent;parent.mesh=mesh;parent.current.pieces.resize(1);
            GpuModels::Instance child=parent;child.mesh=childMesh;GpuModels::Construction(child,.6f,0,0);
            Unit group=unit;group.width=group.height=32;group.hotX=group.hotY=0;group.stockSurfaces=false;group.skinned=std::make_shared<const GpuModels::Instance>(parent);
            group.palette[5]=0;reinterpret_cast<BYTE*>(&group.palette[5])[0]=200;reinterpret_cast<BYTE*>(&group.palette[5])[1]=200;
            for(unsigned n=160;n<=175;++n){group.palette[n]=0;reinterpret_cast<BYTE*>(&group.palette[n])[1]=200;}
            Unit product=group;product.skinned=std::make_shared<const GpuModels::Instance>(child);group.attached.push_back({std::make_shared<const Unit>(product),{14,0,0}});
            auto pixel=[&](int x,int red,int green,int alpha)
            {
                GLint old;glGetIntegerv(0x8CA6,&old);renderer.api.BindFramebuffer(FBO,renderer.fbo);BYTE p[4]={};glReadPixels(x*4+2,6*4+2,1,1,GL_RGBA,GL_UNSIGNED_BYTE,p);renderer.api.BindFramebuffer(FBO,old);
                return p[0]==red && p[1]==green && p[3]==alpha;
            };
            glViewport(0,0,32,32);factoryGroup=Valid(group) && Present(renderer,group,9100001,false) && pixel(6,200,80,255) && pixel(20,0,200,255);
            GpuModels::Construction(child,0,0,1);product.skinned=std::make_shared<const GpuModels::Instance>(child);group.attached[0].unit=std::make_shared<const Unit>(product);
            factoryGroup=factoryGroup && Present(renderer,group,9100002,false) && pixel(6,200,80,255) && pixel(20,200,200,255);
            group.attached.clear();factoryGroup=factoryGroup && Present(renderer,group,9100003,false) && pixel(6,200,80,255) && pixel(20,0,0,0);glViewport(0,0,16,16);
        }
        bool edgeCursor=false,batchParity=false,replacementChecks=false,translatedCopy=false,aaLevels=false,nanoChecks=false,previewChecks=false,failureHold=false,regionRecovery=false,retainedSkip=false;
        {
            auto mesh=std::make_shared<GpuModels::Mesh>();mesh->skeleton.joints.resize(1);mesh->atlasWidth=mesh->atlasHeight=1;mesh->atlas={1};
            UnitPose::Vec3 corners[]={{0,0,0},{8,0,0},{8,0,-8},{0,0,-8}};unsigned order[]={0,1,2,0,2,3};
            for(unsigned corner:order){GpuModels::Vertex v;v.position=corners[corner];v.index=2;mesh->vertices.push_back(v);}
            auto pose=std::make_shared<GpuModels::Instance>();pose->mesh=mesh;pose->current.pieces.resize(1);
            Unit actor=unit;actor.skinned=pose;actor.stockSurfaces=false;actor.width=actor.height=32;actor.hotX=actor.hotY=16;actor.sourceWidth=actor.sourceHeight=16;actor.sourceHotX=actor.sourceHotY=8;
            reinterpret_cast<BYTE*>(&actor.palette[3])[2]=200;
            std::vector<BYTE> sceneEdge(64*64,3),displayEdge(64*64);int identities[2]={};actor.identityToken=reinterpret_cast<uintptr_t>(&identities[0]);
            RECT field={0,0,63,63};g_worldFrame.reset();g_pendingFrame.reset();InterlockedExchange(&g_allUnits,1);InterlockedExchange(&g_world,1);InterlockedExchange(&g_sceneHardware,1);
            FrameComposing(sceneEdge.data(),64,64,64);
            auto body=[&]()
            {
                bool accepted=WantsUnit("ARMWIND",&identities[0]);BeginSubject(&identities[0]);accepted=Publish(Unit(actor)) && accepted;
                ObserveBlit(sceneEdge.data(),64,64,64,field,-4,54,16,16,0x004597B0,true,8,8,1);
                for(int y=54;y<64;++y)memset(sceneEdge.data()+y*64,2,12);EndSubject();return accepted;
            };
            edgeCursor=body() && body() && g_layers.size()==2 && !g_layers[0].draw && g_layers[1].draw && g_tracking.subjects==1;
            BeginDirectPiece(&identities[0],sceneEdge.data(),64);edgeCursor=edgeCursor && OwnDirectPiece();
            NativeStockDraws::PreservedObserve(NativeStockDraws::TexturedQuad,nullptr);RECT whole={0,0,64,64};ObserveWrite(sceneEdge.data(),64,whole);EndDirectPiece();
            auto mask=[&](int x,int y){return g_layers.back().mask[(y-g_layers.back().rect.top)*32+x-g_layers.back().rect.left];};
            edgeCursor=edgeCursor && mask(4,62)==255 && !OwnDirectPiece();
            BYTE rawCursor[16];memset(rawCursor,1,sizeof(rawCursor));rawCursor[2*4+2]=2;
            ObserveBlit(sceneEdge.data(),64,64,64,field,3,60,4,4,0x00480000,false,0,0,1,rawCursor,false);
            BYTE rleCursor[]={1,0,9, 4,0,3,2,1,5, 3,0,3,0,2, 1,0,9};
            ObserveBlit(sceneEdge.data(),64,64,64,field,7,60,4,4,0x00480000,false,0,0,1,rleCursor,true);
            sceneEdge[61*64+8]=1;sceneEdge[62*64+8]=2;
            edgeCursor=edgeCursor && mask(4,62)==255 && mask(5,62)==0 && mask(7,62)==255 && mask(8,62)==0 && mask(8,61)==0;
            BeginSubject(&identities[1]);ObserveBlit(sceneEdge.data(),64,64,64,field,90,90,16,16,0x004597B0,false);EndSubject();edgeCursor=edgeCursor && g_tracking.subjects==1;
            FrameLocked(displayEdge.data(),64,64,64);ObserveFrameCopy(displayEdge.data(),64,64,64,sceneEdge.data(),64,64,64,0,0);memcpy(displayEdge.data(),sceneEdge.data(),4096);FrameCopied();
            CaptureFinalFrame(displayEdge.data(),64,64,64);FramePresented();
            edgeCursor=edgeCursor && g_worldFrame && g_worldFrame->layers.size()==2 && g_worldFrame->indices[62*64+4]==3 && g_worldFrame->indices[62*64+5]==2 && g_worldFrame->indices[61*64+8]==1 && displayEdge[62*64+4]==2;
            glViewport(0,0,128,128);
            if(edgeCursor)
            {
                GpuModels::AllowBatch(false);edgeCursor=PresentWorld(renderer,*g_worldFrame);
                renderer.api.BindFramebuffer(FBO,renderer.worldFbo);std::vector<BYTE> before(128*128*4),after(before.size());glReadPixels(0,0,128,128,GL_RGBA,GL_UNSIGNED_BYTE,before.data());renderer.api.BindFramebuffer(FBO,0);
                GpuModels::AllowBatch(true);batchParity=PresentWorld(renderer,*g_worldFrame);
                renderer.api.BindFramebuffer(FBO,renderer.worldFbo);glReadPixels(0,0,128,128,GL_RGBA,GL_UNSIGNED_BYTE,after.data());renderer.api.BindFramebuffer(FBO,0);
                if(before!=after || after[(1*128+13)*4]!=200)printf("BATCH-TEST samePixels=%u expectedModelSample=%u,%u,%u present=%u\n",before==after,after[(1*128+13)*4],after[(1*128+13)*4+1],after[(1*128+13)*4+2],batchParity);
                batchParity=batchParity && before==after && after[(1*128+13)*4]==200;
            }
            WorldFrame army;static_cast<Layer&>(army)=g_worldFrame?static_cast<const Layer&>(*g_worldFrame):Layer();army.width=320;army.height=256;army.backgroundPrepared=true;army.frame=9876543;army.indices.assign(320*256,3);army.layers.clear();
            int ids[80]={};for(unsigned n=0;n<80;++n){Layer layer;layer.identity=&ids[n];layer.unit=std::make_shared<const Unit>(actor);layer.serial=8000000+n;layer.rect={static_cast<LONG>((n%10)*32),static_cast<LONG>((n/10)*32),static_cast<LONG>((n%10)*32+32),static_cast<LONG>((n/10)*32+32)};layer.background.assign(1024,3);layer.mask.assign(1024,255);army.layers.push_back(std::move(layer));}
            static_cast<Layer&>(army)=army.layers[0];glViewport(0,0,640,512);LARGE_INTEGER frequency;QueryPerformanceFrequency(&frequency);
            auto timed=[&](bool batch,bool clipped=false)
            {
                GpuModels::AllowBatch(batch);g_testClippedClear=clipped;glFinish();LARGE_INTEGER begin,end;QueryPerformanceCounter(&begin);bool good=PresentWorld(renderer,army);glFinish();QueryPerformanceCounter(&end);if(!good)printf("BATCH-TEST timed present failed batch=%u\n",batch);batchParity=batchParity && good;return (end.QuadPart-begin.QuadPart)*1000.0/frequency.QuadPart;
            };
            timed(false);timed(true);timed(true,true);std::vector<double> baseline,batched,clipped;
            for(unsigned n=0;n<11;++n)for(unsigned j=0;j<3;++j){unsigned mode=(n+j)%3;if(!mode)baseline.push_back(timed(false));else if(mode==1)batched.push_back(timed(true));else clipped.push_back(timed(true,true));}
            std::sort(baseline.begin(),baseline.end());std::sort(batched.begin(),batched.end());std::sort(clipped.begin(),clipped.end());
            printf("Skeletal batch timing: models=80 output=640x512 includesGpuCompletion=1 unbatchedFullClearMedianMs=%.3f batchedFullClearMedianMs=%.3f batchedClippedClearMedianMs=%.3f syntheticOnly=1 gameFPS=unmeasured\n",baseline[5],batched[5],clipped[5]);
            GpuModels::AllowBatch(true);g_testClippedClear=false;
            // Match the reported mixed scene: a large canvas has been seen,
            // then a group of small moving models is submitted every frame.
            {
                State state(renderer.api);Unit large=actor;large.width=large.height=512;
                Layer warm;warm.unit=std::make_shared<const Unit>(large);warm.serial=9200000;
                batchParity=LayerImage(renderer,warm,state,true)!=nullptr && batchParity;
            }
            std::vector<double> sharedTarget,sizeClasses;
            for(unsigned n=0;n<13;++n)for(unsigned j=0;j<2;++j)
            {
                g_testSingleScratch=((n+j)%2)==0;double elapsed=timed(true);
                if(n)(g_testSingleScratch?sharedTarget:sizeClasses).push_back(elapsed);
            }
            std::sort(sharedTarget.begin(),sharedTarget.end());std::sort(sizeClasses.begin(),sizeClasses.end());
            printf("Mixed-size skeletal timing: models=80 warmedCanvas=512x512 smallCanvas=32x32 AA=16 includesGpuCompletion=1 sharedTargetMedianMs=%.3f sizeClassMedianMs=%.3f syntheticOnly=1 gameFPS=unmeasured\n",sharedTarget[6],sizeClasses[6]);
            g_testSingleScratch=false;
            unsigned uploadsBeforeAA=GpuModels::GeometryUploads();aaLevels=true;
            for(unsigned level=0;level<=4;++level)
            {
                unsigned sx=1u<<((level+1)/2),sy=1u<<(level/2);Unit variant=actor;variant.rasterScale=sx;variant.rasterScaleY=sy;
                glViewport(0,0,64,64);aaLevels=Present(renderer,variant,9100100+level,false) && aaLevels;
                glBindTexture(GL_TEXTURE_2D,renderer.color);GLint textureWidth=0,textureHeight=0;glGetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_WIDTH,&textureWidth);glGetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_HEIGHT,&textureHeight);
                aaLevels=aaLevels && textureWidth==static_cast<GLint>(variant.width*sx) && textureHeight==static_cast<GLint>(variant.height*sy);
                WorldFrame grid=army;grid.layers.resize(1);grid.layers[0].unit=std::make_shared<const Unit>(variant);static_cast<Layer&>(grid)=grid.layers[0];
                glViewport(0,0,640,512);aaLevels=PresentWorld(renderer,grid) && aaLevels;BYTE pixel[4]={};renderer.api.BindFramebuffer(FBO,renderer.worldFbo);glReadPixels(41,471,1,1,GL_RGBA,GL_UNSIGNED_BYTE,pixel);renderer.api.BindFramebuffer(FBO,0);
                aaLevels=aaLevels && pixel[0]==200 && pixel[1]==80 && pixel[2]==0;
            }
            GLint savedLimit=renderer.maxTextureSize;renderer.maxTextureSize=192;Unit capped=actor;capped.height=64;capped.rasterScale=capped.rasterScaleY=4;
            {State state(renderer.api);aaLevels=RenderUnit(renderer,capped) && renderer.scale==4 && renderer.scaleY==2 && aaLevels;}renderer.maxTextureSize=savedLimit;
            printf("Skeletal AA: off2x4x8x16xTargetDimensionsWorldAspectAndOrdered16xTo8xLimitFallback=%u\n",aaLevels);
            aaLevels=aaLevels && GpuModels::GeometryUploads()==uploadsBeforeAA;
            {
                auto panels=std::make_shared<GpuModels::Mesh>(*actor.skinned->mesh);auto front=panels->vertices;
                for(auto& vertex:front){vertex.position.y+=.25f;vertex.position.z-=.125f;vertex.index=6;}
                panels->vertices.insert(panels->vertices.begin(),front.begin(),front.end());
                auto instance=std::make_shared<GpuModels::Instance>(*actor.skinned);instance->mesh=panels;
                Unit colourOnly=actor;colourOnly.skinned=instance;colourOnly.hasHeight=false;colourOnly.rasterScale=1;colourOnly.palette[6]=0x0000C800;
                State state(renderer.api);bool keptDepth=RenderUnit(renderer,colourOnly);BYTE pixel[4]={};
                renderer.api.BindFramebuffer(FBO,renderer.fbo);glReadPixels(20,20,1,1,GL_RGBA,GL_UNSIGNED_BYTE,pixel);
                keptDepth=keptDepth && pixel[0]==0 && pixel[1]>=180;
                printf("Skeletal completion: colourOnlyStockCacheStillUsesNativeDepthForFinishedModelAndThinDoors=%u\n",keptDepth);
                aaLevels=aaLevels && keptDepth;
            }
            memset(sceneEdge.data(),3,sceneEdge.size());g_worldFrame.reset();g_pendingFrame.reset();InterlockedExchange(&g_backendGood,1);InterlockedExchange(&g_forceCPU,0);
            FrameComposing(sceneEdge.data(),64,64,64);WantsUnit("ARMTHOVR",&identities[0]);BeginSubject(&identities[0]);
            replacementChecks=AdmitReplacement(Unit(actor),sceneEdge.data(),64,64,64,field,32,32);
            EndSubject();BeginDirectPiece(&identities[0],sceneEdge.data(),64);replacementChecks=replacementChecks && ReplacedPiece();EndDirectPiece();
            if(g_layers.empty()){printf("REPLACEMENT-TEST admission failed ready=%u backend=%ld force=%ld active=%u retain=%u\n",g_candidateReady,g_backendGood,g_forceCPU,TrackingActive(),g_retainFrame);return 3;}
            actor.palette[4]=0x0000C800;g_layers[0].unit=std::make_shared<const Unit>(actor);
            RECT dot={34,34,36,36};nanoChecks=BeginNano(sceneEdge.data(),64,field,dot,4);
            for(int y=34;y<36;++y)memset(sceneEdge.data()+y*64+34,4,2);EndNano();
            RECT cursor={34,34,35,35};ObserveWrite(sceneEdge.data(),64,cursor);sceneEdge[34*64+34]=1;
            FrameLocked(displayEdge.data(),64,64,64);ObserveFrameCopy(displayEdge.data(),64,64,64,sceneEdge.data(),64,64,64,0,0);memcpy(displayEdge.data(),sceneEdge.data(),4096);FrameCopied();CaptureFinalFrame(displayEdge.data(),64,64,64);FramePresented();
            replacementChecks=replacementChecks && g_worldFrame && g_worldFrame->indices[32*64+32]==3 && sceneEdge[32*64+32]==3 && g_worldFrame->layers[0].cpuSkipped;
            if(!g_worldFrame){printf("REPLACEMENT-TEST no owned frame candidate=%u copied=%u dimensions=%ux%u\n",g_candidateReady,g_tracking.copied,g_candidate.width,g_candidate.height);return 3;}
            nanoChecks=nanoChecks && g_worldFrame && g_worldFrame->layers.size()==2 && g_worldFrame->indices[35*64+35]==3 && g_worldFrame->indices[34*64+34]==1;
            glViewport(0,0,320,320);nanoChecks=nanoChecks && PresentWorld(renderer,*g_worldFrame);
            renderer.api.BindFramebuffer(FBO,renderer.worldFbo);BYTE center[4]={},corner[4]={},opaqueCursor[4]={};
            glReadPixels(175,144,1,1,GL_RGBA,GL_UNSIGNED_BYTE,center);glReadPixels(179,149,1,1,GL_RGBA,GL_UNSIGNED_BYTE,corner);glReadPixels(171,148,1,1,GL_RGBA,GL_UNSIGNED_BYTE,opaqueCursor);renderer.api.BindFramebuffer(FBO,0);
            nanoChecks=nanoChecks && center[1]>150 && corner[0]>center[0] && opaqueCursor[0]==0 && opaqueCursor[1]==0;
            auto replay=+[](void*,BYTE* pixels,int pitch)->bool{for(int y=32;y<40;++y)memset(pixels+y*pitch+32,2,8);return true;};
            // Rebuild a skipped model without overwriting opaque cursor pixels;
            // then restore the stock particle over the reconstructed model.
            g_tracking.active=true;g_tracking.subject=false;g_trackingThread=GetCurrentThreadId();g_layers=g_worldFrame->layers;g_currentCandidate=false;
            replacementChecks=replacementChecks && ReplaySoftware(&identities[0],replay,nullptr);
            RestoreSoftwareOverlays();g_frameOmitted=false;replacementChecks=replacementChecks && sceneEdge[32*64+32]==2 && displayEdge[32*64+32]==2 && displayEdge[34*64+34]==1 && displayEdge[35*64+35]==4;
            memset(sceneEdge.data(),3,4096);g_worldFrame.reset();g_pendingFrame.reset();FrameComposing(sceneEdge.data(),64,64,64);WantsUnit("ARMVULC",&identities[0]);BeginSubject(&identities[0]);
            translatedCopy=AdmitReplacement(Unit(actor),sceneEdge.data(),64,64,64,field,32,32);EndSubject();
            FrameLocked(displayEdge.data(),64,64,64);ObserveFrameCopy(displayEdge.data(),64,64,64,sceneEdge.data(),64,64,64,-3,2);
            memset(displayEdge.data(),3,4096);FrameCopied();CaptureFinalFrame(displayEdge.data(),64,64,64);FramePresented();
            translatedCopy=translatedCopy && g_worldFrame && g_worldFrame->layers[0].rect.left==13 && g_worldFrame->layers[0].rect.top==18;
            glViewport(0,0,128,128);translatedCopy=translatedCopy && PresentWorld(renderer,*g_worldFrame);renderer.api.BindFramebuffer(FBO,renderer.worldFbo);BYTE moved[4]={};glReadPixels(63,55,1,1,GL_RGBA,GL_UNSIGNED_BYTE,moved);renderer.api.BindFramebuffer(FBO,0);translatedCopy=translatedCopy && moved[0]==200;
            memset(sceneEdge.data(),3,4096);g_worldFrame.reset();g_pendingFrame.reset();FrameComposing(sceneEdge.data(),64,64,64);
            previewChecks=BeginPreview(Unit(actor),&identities[1],20,20,RECT{0,0,64,64});BYTE ghostPixels[4]={0,4,4,0};
            ObserveBlit(sceneEdge.data(),64,64,64,field,20,20,2,2,0x00600000,false,0,0,0,ghostPixels,false);sceneEdge[20*64+21]=4;sceneEdge[21*64+20]=4;EndPreview();
            previewChecks=previewChecks && g_layers.size()==1 && !g_layers[0].counted && g_layers[0].softwareMask[(20-g_layers[0].rect.top)*32+21-g_layers[0].rect.left]==255 && g_layers[0].softwareMask[(20-g_layers[0].rect.top)*32+20-g_layers[0].rect.left]==0;
            FrameLocked(displayEdge.data(),64,64,64);ObserveFrameCopy(displayEdge.data(),64,64,64,sceneEdge.data(),64,64,64,0,0);memcpy(displayEdge.data(),sceneEdge.data(),4096);FrameCopied();CaptureFinalFrame(displayEdge.data(),64,64,64);FramePresented();
            previewChecks=previewChecks && g_worldFrame && g_worldFrame->indices[20*64+21]==3;
            auto completeRetainedFrame=g_worldFrame;
            memset(sceneEdge.data(),3,4096);g_worldFrame.reset();g_pendingFrame.reset();InterlockedExchange(&g_backendGood,1);InterlockedExchange(&g_forceCPU,0);
            FrameComposing(sceneEdge.data(),64,64,64);WantsUnit("ARMTHOVR",&identities[0]);BeginSubject(&identities[0]);
            Unit firstReplacement=actor;firstReplacement.identityToken=reinterpret_cast<uintptr_t>(&identities[0]);regionRecovery=AdmitReplacement(std::move(firstReplacement),sceneEdge.data(),64,64,64,field,32,32);EndSubject();
            RECT between={37,35,39,37};regionRecovery=regionRecovery && BeginNano(sceneEdge.data(),64,field,between,4);
            for(int y=35;y<37;++y)memset(sceneEdge.data()+y*64+37,4,2);EndNano();
            WantsUnit("ARMTSHIP",&identities[1]);BeginSubject(&identities[1]);Unit secondReplacement=actor;secondReplacement.identityToken=reinterpret_cast<uintptr_t>(&identities[1]);
            regionRecovery=regionRecovery && AdmitReplacement(std::move(secondReplacement),sceneEdge.data(),64,64,64,field,36,32);EndSubject();
            static const void* recoveryIds[2]={};recoveryIds[0]=&identities[0];recoveryIds[1]=&identities[1];
            static int recoveryContexts[2][3]={{32,32,2},{36,32,5}};static unsigned recoveryDraws=0;recoveryDraws=0;
            static SoftwareDraw recoveryDraw=+[](void* context,BYTE* pixels,int pitch)->bool
            {++recoveryDraws;const int* p=static_cast<const int*>(context);for(int y=p[1];y<p[1]+8;++y)memset(pixels+y*pitch+p[0],p[2],8);return true;};
            SetSoftwareRegionRecovery(+[](const void* identity,const RECT& bounds)
            {
                unsigned index=identity==recoveryIds[0]?0:identity==recoveryIds[1]?1:2;
                if(index==2 || !ReplaySoftware(identity,recoveryDraw,recoveryContexts[index],true,&bounds))throw 1;
            });
            RECT conservative={35,33,40,38};ObserveConservativeWrite(sceneEdge.data(),64,conservative);
            regionRecovery=regionRecovery && sceneEdge[35*64+37]==5 && sceneEdge[35*64+35]==2 && recoveryDraws==2;
            FrameLocked(displayEdge.data(),64,64,64);ObserveFrameCopy(displayEdge.data(),64,64,64,sceneEdge.data(),64,64,64,0,0);memcpy(displayEdge.data(),sceneEdge.data(),4096);FrameCopied();
            RECT uiText={40,34,42,36};ObserveDisplayWrite(&uiText);displayEdge[34*64+40]=0;
            regionRecovery=regionRecovery && displayEdge[34*64+41]==5 && sceneEdge[34*64+41]==5 && recoveryDraws==2;
            SetSoftwareRecovery(RecoverSoftwareLayers);RejectCandidate("synthetic-abandon-after-conservative-effect");
            regionRecovery=regionRecovery && sceneEdge[35*64+41]==5 && sceneEdge[35*64+33]==2 && sceneEdge[35*64+37]==5 && sceneEdge[35*64+45]==3 && displayEdge[34*64+40]==0 && recoveryDraws==2;
            SetSoftwareRecovery(nullptr);SetSoftwareRegionRecovery(nullptr);
            {
                // The large-canvas regression must visit the effect span, not
                // 2048*2048 texels for EACH of hundreds of single-pixel writes.
                FrameComposing(sceneEdge.data(),64,64,64);
                Unit huge=actor;huge.width=huge.height=2048;huge.hotX=huge.hotY=0;
                Layer layer;layer.identity=&identities[0];layer.unit=std::make_shared<const Unit>(std::move(huge));layer.rect={0,0,2048,2048};
                layer.mask.assign(2048*2048,255);layer.softwareMask.assign(2048*2048,255);layer.softwarePixels.assign(2048*2048,2);
                g_layers.push_back(std::move(layer));g_candidateReady=true;
                unsigned long long before=g_testRecoveryVisits;RECT pixel={10,10,11,11};
                for(unsigned n=0;n<1000;++n)regionRecovery=ReplaySoftware(&identities[0],recoveryDraw,recoveryContexts[0],true,&pixel) && regionRecovery;
                bool bounded=g_testRecoveryVisits-before==1000 && sceneEdge[10*64+10]==2;
                printf("Skeletal recovery scaling: canvas=2048x2048 effectPixels=1000 visitedPixels=%llu boundedToEffect=%u\n",g_testRecoveryVisits-before,bounded);
                regionRecovery=regionRecovery && bounded;
                g_layerVisits.push_back(0);ReindexSmokeLayers();
                BYTE effectPixels[9]={1,1,1,1,2,1,1,1,1};NativeStockDraws::Gaf effect={};effect.width=effect.height=3;effect.key=1;effect.color=effectPixels;
                NativeStockDraws::Target target={};target.width=target.height=target.pitch=64;target.pixels=sceneEdge.data();target.clip=field;
                DWORD effectArgs[]={0,reinterpret_cast<DWORD>(&target),reinterpret_cast<DWORD>(&effect),10,10};NativeStockDraws::Observe(NativeStockDraws::Image,effectArgs);
                bool exactEffect=g_layers[0].mask[11*2048+11]==0 && g_layers[0].mask[10*2048+10]==255 && g_layers[0].mask[12*2048+12]==255;
                printf("Skeletal effect footprint: transparentEffectPaddingDoesNotRevertUnderlyingNativeModel=%u\n",exactEffect);
                regionRecovery=regionRecovery && exactEffect;
                FrameComposing(sceneEdge.data(),64,64,64);WantsUnit("ARMAH",&identities[0]);BeginSubject(&identities[1]);
                Unit mismatched=actor;mismatched.identityToken=reinterpret_cast<uintptr_t>(&identities[0]);
                bool identityGuard=!AdmitReplacement(std::move(mismatched),sceneEdge.data(),64,64,64,field,32,32) && !g_currentCandidate && g_layers.empty();
                printf("Skeletal identity: priorSubjectPacketCannotBeAdmittedForUncapturedOrCloakedNeighbour=%u\n",identityGuard);
                regionRecovery=regionRecovery && identityGuard;EndSubject();
            }
            {
                g_worldFrame.reset();g_pendingFrame.reset();memset(sceneEdge.data(),3,sceneEdge.size());
                FrameComposing(sceneEdge.data(),64,64,64);WantsUnit("ARMCLAW",&identities[0]);BeginSubject(&identities[0]);
                Unit cloak=actor;cloak.identityToken=reinterpret_cast<uintptr_t>(&identities[0]);cloak.opacity=.5f;cloak.palette[2]=0x000000C8;cloak.palette[3]=0x00C80000;
                auto blend=std::make_shared<std::vector<BYTE>>(65536);for(unsigned source=0;source<256;++source)for(unsigned target=0;target<256;++target)(*blend)[source*256+target]=static_cast<BYTE>(source*2+target);cloak.blend=blend;
                bool nativeCloak=AdmitReplacement(Unit(cloak),sceneEdge.data(),64,64,64,field,32,32);EndSubject();
                if(!nativeCloak)printf("CLOAK-TEST admission backend=%ld force=%ld retain=%u frameOmitted=%u layers=%u\n",g_backendGood,g_forceCPU,g_retainFrame,g_frameOmitted,static_cast<unsigned>(g_layers.size()));
                FrameLocked(displayEdge.data(),64,64,64);ObserveFrameCopy(displayEdge.data(),64,64,64,sceneEdge.data(),64,64,64,0,0);memcpy(displayEdge.data(),sceneEdge.data(),4096);FrameCopied();CaptureFinalFrame(displayEdge.data(),64,64,64);FramePresented();
                glViewport(0,0,128,128);nativeCloak=nativeCloak && g_worldFrame && PresentWorld(renderer,*g_worldFrame);BYTE sample[4]={};
                renderer.api.BindFramebuffer(FBO,renderer.worldFbo);glReadPixels(73,55,1,1,GL_RGBA,GL_UNSIGNED_BYTE,sample);renderer.api.BindFramebuffer(FBO,0);
                printf("CLOAK-TEST output native=%u rgb=%u,%u,%u cpu=%u\n",nativeCloak,sample[0],sample[1],sample[2],sceneEdge[36*64+36]);
                nativeCloak=nativeCloak && abs(sample[0]-100)<=1 && abs(sample[2]-100)<=1 && sceneEdge[36*64+36]==3;
                // Publishing transfers the ledger to the owned render packet.
                // Effects/recovery run before that transfer, on a fresh frame.
                g_worldFrame.reset();g_pendingFrame.reset();memset(sceneEdge.data(),3,sceneEdge.size());
                FrameComposing(sceneEdge.data(),64,64,64);WantsUnit("ARMCLAW",&identities[0]);BeginSubject(&identities[0]);
                nativeCloak=AdmitReplacement(Unit(cloak),sceneEdge.data(),64,64,64,field,32,32) && nativeCloak;EndSubject();
                FrameLocked(displayEdge.data(),64,64,64);ObserveFrameCopy(displayEdge.data(),64,64,64,sceneEdge.data(),64,64,64,0,0);memcpy(displayEdge.data(),sceneEdge.data(),4096);FrameCopied();
                RECT hit={36,36,37,37};nativeCloak=ReplaySoftware(&identities[0],recoveryDraw,recoveryContexts[0],true,&hit) && nativeCloak;
                nativeCloak=nativeCloak && sceneEdge[36*64+36]==7 && displayEdge[36*64+36]==7;
                printf("CLOAK-TEST region good=%u cpu=%u display=%u\n",nativeCloak,sceneEdge[36*64+36],displayEdge[36*64+36]);
                ObserveWrite(displayEdge.data(),64,hit);sceneEdge[36*64+36]=9;displayEdge[36*64+36]=9;
                SetSoftwareRegionRecovery(+[](const void* identity,const RECT& bounds){if(!ReplaySoftware(identity,recoveryDraw,recoveryContexts[0],true,&bounds))throw 1;});
                SetSoftwareRecovery(RecoverSoftwareLayers);RejectCandidate("synthetic-cloak-full-recovery-after-hit");
                nativeCloak=nativeCloak && sceneEdge[36*64+37]==7 && sceneEdge[36*64+36]==9;
                printf("CLOAK-TEST full good=%u neighbour=%u hit=%u\n",nativeCloak,sceneEdge[36*64+37],sceneEdge[36*64+36]);
                printf("Skeletal cloak: smoothTransparentNativeGroupCpuBodyAbsentExactPaletteRecoveryAndLaterHitPreserved=%u\n",nativeCloak);
                regionRecovery=regionRecovery && nativeCloak;SetSoftwareRecovery(nullptr);SetSoftwareRegionRecovery(nullptr);
            }
            {
                BYTE shadow[64]={},blast[16];memset(blast,4,sizeof(blast));shadow[9]=1;blast[0]=1;
                BYTE rle[]={4,0,3,2,5,3,5,0,12,1,5,5,1};
                auto blend=std::make_shared<std::vector<BYTE>>(65536);
                for(unsigned source=0;source<256;++source)for(unsigned target=0;target<256;++target)(*blend)[source*256+target]=static_cast<BYTE>(source==0?6:source==4?7:target);
                auto effects=[&]()
                {
                    g_worldFrame.reset();g_pendingFrame.reset();memset(sceneEdge.data(),3,sceneEdge.size());InterlockedExchange(&g_backendGood,1);InterlockedExchange(&g_forceCPU,0);
                    FrameComposing(sceneEdge.data(),64,64,64);WantsUnit("ARMCOM",&identities[0]);BeginSubject(&identities[0]);
                    Unit model=actor;model.identityToken=reinterpret_cast<uintptr_t>(&identities[0]);model.palette[0]=0;model.palette[2]=0x000000C8;model.palette[3]=0x00C80000;model.palette[4]=0x0000C800;model.palette[5]=0x00C8C8C8;model.palette[6]=0x00640000;model.palette[7]=0x00006464;
                    bool good=AdmitReplacement(std::move(model),sceneEdge.data(),64,64,64,field,32,32);
                    good=CaptureWorldSprite(sceneEdge.data(),64,field,30,30,8,8,shadow,1,false,true,blend,true) && good;EndSubject();
                    good=CaptureWorldSprite(sceneEdge.data(),64,field,34,34,4,4,blast,1,false,true,blend) && good;
                    good=CaptureWorldSprite(sceneEdge.data(),64,field,36,30,4,2,rle,1,true,false) && good;
                    size_t count=g_layers.size();BYTE invalidRle[]={255,0};
                    good=!CaptureWorldSprite(sceneEdge.data(),64,field,0,0,4,4,blast,1,false,false) && good;
                    good=!CaptureWorldSprite(sceneEdge.data(),64,field,34,34,4,2,invalidRle,1,true,false) && good;
                    InterlockedExchange(&g_backendGood,0);good=!CaptureWorldSprite(sceneEdge.data(),64,field,34,34,4,4,blast,1,false,false) && good;InterlockedExchange(&g_backendGood,1);
                    good=good && g_layers.size()==count && std::all_of(sceneEdge.begin(),sceneEdge.end(),[](BYTE value){return value==3;});
                    return good;
                };
                bool nativeEffects=effects() && g_layers.size()==4 && g_layers[0].sprite && !g_layers[1].sprite && g_layers[2].sprite && g_layers[3].sprite;
                const BYTE expectedRle[]={1,5,1,1,1,5,5,1};
                nativeEffects=nativeEffects && g_layers[3].sprite->pixels==std::vector<BYTE>(expectedRle,expectedRle+8) && g_layers[1].mask[19*32+19]==255 && sceneEdge[36*64+36]==3;
                FrameLocked(displayEdge.data(),64,64,64);ObserveFrameCopy(displayEdge.data(),64,64,64,sceneEdge.data(),64,64,64,0,0);memcpy(displayEdge.data(),sceneEdge.data(),4096);FrameCopied();CaptureFinalFrame(displayEdge.data(),64,64,64);FramePresented();
                glViewport(0,0,128,128);GLint oldActive=0,oldTexture=0,oldUnpack=0,oldScissor[4]={},oldProgram=0;GLboolean oldScissoring=glIsEnabled(GL_SCISSOR_TEST);
                glGetIntegerv(0x84E0,&oldActive);renderer.api.ActiveTexture(TEX0+3);glGetIntegerv(GL_TEXTURE_BINDING_2D,&oldTexture);glGetIntegerv(GL_UNPACK_ALIGNMENT,&oldUnpack);glGetIntegerv(GL_SCISSOR_BOX,oldScissor);glGetIntegerv(0x8B8D,&oldProgram);
                GLuint foreign=0;glGenTextures(1,&foreign);glBindTexture(GL_TEXTURE_2D,foreign);glPixelStorei(GL_UNPACK_ALIGNMENT,8);glScissor(3,4,5,6);glEnable(GL_SCISSOR_TEST);
                nativeEffects=nativeEffects && g_worldFrame && PresentWorld(renderer,*g_worldFrame);
                GLint active=0,texture=0,unpack=0,scissor[4]={},program=0;glGetIntegerv(0x84E0,&active);glGetIntegerv(GL_TEXTURE_BINDING_2D,&texture);glGetIntegerv(GL_UNPACK_ALIGNMENT,&unpack);glGetIntegerv(GL_SCISSOR_BOX,scissor);glGetIntegerv(0x8B8D,&program);
                bool spriteState=active==TEX0+3 && texture==static_cast<GLint>(foreign) && unpack==8 && glIsEnabled(GL_SCISSOR_TEST) && scissor[0]==3 && scissor[1]==4 && scissor[2]==5 && scissor[3]==6 && program==oldProgram;
                nativeEffects=nativeEffects && spriteState;renderer.api.ActiveTexture(TEX0+3);glBindTexture(GL_TEXTURE_2D,oldTexture);glDeleteTextures(1,&foreign);renderer.api.ActiveTexture(oldActive);glPixelStorei(GL_UNPACK_ALIGNMENT,oldUnpack);glScissor(oldScissor[0],oldScissor[1],oldScissor[2],oldScissor[3]);if(!oldScissoring)glDisable(GL_SCISSOR_TEST);
                auto pixel=[&](int x,int y,int red,int green,int blue)
                {
                    BYTE rgba[4]={};renderer.api.BindFramebuffer(FBO,renderer.worldFbo);glReadPixels(x*2+1,(63-y)*2+1,1,1,GL_RGBA,GL_UNSIGNED_BYTE,rgba);renderer.api.BindFramebuffer(FBO,0);
                    bool good=abs(rgba[0]-red)<=1 && abs(rgba[1]-green)<=1 && abs(rgba[2]-blue)<=1;
                    if(!good)printf("SPRITE-TEST pixel=%d,%d actual=%u,%u,%u expected=%d,%d,%d\n",x,y,rgba[0],rgba[1],rgba[2],red,green,blue);return good;
                };
                nativeEffects=pixel(36,36,100,100,0) && pixel(30,34,0,0,100) && pixel(32,34,200,0,0) && nativeEffects;
                unsigned uploads=renderer.spriteUploads;nativeEffects=PresentWorld(renderer,*g_worldFrame) && renderer.spriteUploads==uploads && nativeEffects;
                nativeEffects=effects() && nativeEffects;
                SetSoftwareRegionRecovery(+[](const void* identity,const RECT& bounds){if(!ReplaySoftware(identity,recoveryDraw,recoveryContexts[0],true,&bounds))throw 1;});SetSoftwareRecovery(RecoverSoftwareLayers);
                RECT ui={35,35,36,36};ObserveConservativeWrite(sceneEdge.data(),64,ui);nativeEffects=nativeEffects && sceneEdge[35*64+35]==7;sceneEdge[35*64+35]=5;
                RejectCandidate("synthetic-gpu-sprite-abandon-after-ui");
                nativeEffects=nativeEffects && sceneEdge[36*64+36]==7 && sceneEdge[34*64+30]==6 && sceneEdge[34*64+32]==2 && sceneEdge[30*64+37]==5 && sceneEdge[30*64+36]==6 && sceneEdge[35*64+35]==5;
                printf("Skeletal GPU effects: rawAndRleOwnedSpritesShadowBehindOwnUnitExplosionAboveNativeModelNoCpuBodyOrEffectPixelsAndCachedTextureReuse=%u exactPaletteRecoveryAndLaterUiPreserved=%u uploads=%u\n",nativeEffects,nativeEffects,uploads);
                printf("Skeletal GPU sprite guards: terrainOnlyMalformedRleAndUnreadyBackendUseStockWithoutLedgerMutation=%u foreignTextureUnpackScissorAndProgramRestored=%u\n",nativeEffects,spriteState);
                regionRecovery=regionRecovery && nativeEffects;SetSoftwareRecovery(nullptr);SetSoftwareRegionRecovery(nullptr);
                // Compare the R79 mixed packet to the individual native
                // model and sprite entries on the same display target.
                auto mixedExplosion=[&](bool batched,std::vector<BYTE>& rgba)
                {
                    memset(sceneEdge.data(),3,sceneEdge.size());
                    g_tracking.active=false;g_worldFrame.reset();g_pendingFrame.reset();g_frameOmitted=false;
                    InterlockedExchange(&g_backendGood,1);InterlockedExchange(&g_forceCPU,0);
                    FrameComposing(sceneEdge.data(),64,64,64);
                    WantsUnit("ARMCOM",&identities[0]);BeginSubject(&identities[0]);
                    const bool anchor=AdmitReplacement(Unit(actor),sceneEdge.data(),64,64,64,field,32,32);
                    EndSubject();
                    if(!anchor)return false;
                    Unit model=actor;
                    model.palette[2]=0x000000E0;
                    BYTE cover[16];
                    memset(cover,4,sizeof(cover));
                    bool captured=false;
                    if(batched)
                    {
                        BattleDraw body={};
                        body.x=36;body.y=36;body.model=std::make_shared<const Unit>(model);
                        BattleDraw keyed={35,35,4,4,cover,1,false,BattleSpriteMode::Keyed,{},{}};
                        captured=CaptureBattlePass(sceneEdge.data(),64,field,{body,keyed},BattlePass::Explosions);
                    }
                    else
                    {
                        captured=CaptureEffect(std::move(model),sceneEdge.data(),64,field,36,36) &&
                            CaptureWorldSprite(sceneEdge.data(),64,field,35,35,4,4,cover,1,false,false);
                    }
                    if(!captured)return false;
                    FrameLocked(displayEdge.data(),64,64,64);
                    ObserveFrameCopy(displayEdge.data(),64,64,64,sceneEdge.data(),64,64,64,0,0);
                    memcpy(displayEdge.data(),sceneEdge.data(),4096);
                    FrameCopied();CaptureFinalFrame(displayEdge.data(),64,64,64);FramePresented();
                    glViewport(0,0,128,128);
                    if(!g_worldFrame || !PresentWorld(renderer,*g_worldFrame))return false;
                    rgba.resize(128*128*4);
                    renderer.api.BindFramebuffer(FBO,renderer.worldFbo);
                    glReadPixels(0,0,128,128,GL_RGBA,GL_UNSIGNED_BYTE,rgba.data());
                    renderer.api.BindFramebuffer(FBO,0);
                    return true;
                };
                std::vector<BYTE> leafOutput,batchOutput;
                const bool mixedParity=mixedExplosion(false,leafOutput) && mixedExplosion(true,batchOutput) &&
                    leafOutput==batchOutput;
                printf("R79 mixed explosions: batched place and painter order match both GPU leaves=%u\n",mixedParity);
                regionRecovery=regionRecovery && mixedParity;

            }
            {
                auto lights=std::make_shared<std::vector<BYTE>>(8192);
                for(unsigned row=0;row<32;++row)for(unsigned target=0;target<256;++target)(*lights)[row*256+target]=row==15?7:static_cast<BYTE>(target);
                g_worldFrame.reset();g_pendingFrame.reset();memset(sceneEdge.data(),3,sceneEdge.size());InterlockedExchange(&g_backendGood,1);InterlockedExchange(&g_forceCPU,0);
                g_tracking.active=false;g_frameOmitted=false;FrameComposing(sceneEdge.data(),64,64,64);WantsUnit("ARMCOM",&identities[0]);BeginSubject(&identities[0]);
                bool lighting=AdmitReplacement(Unit(actor),sceneEdge.data(),64,64,64,field,32,32);EndSubject();
                BYTE raw[16];memset(raw,94,sizeof(raw));BYTE rle[]={2,0,14,94,2,0,14,94,2,0,14,94,2,0,14,94};
                lighting=CaptureWorldSprite(sceneEdge.data(),64,field,34,34,4,4,raw,0,false,false,lights,false,true) &&
                    CaptureWorldSprite(sceneEdge.data(),64,field,40,34,4,4,rle,0,true,false,lights,false,true) && lighting;
                BYTE invalid[1]={78};size_t layers=g_layers.size();lighting=!CaptureWorldSprite(sceneEdge.data(),64,field,35,35,1,1,invalid,0,false,false,lights,false,true) && g_layers.size()==layers && lighting;
                lighting=lighting && g_layers[0].mask[19*32+19]==255 && sceneEdge[36*64+36]==3;
                FrameLocked(displayEdge.data(),64,64,64);ObserveFrameCopy(displayEdge.data(),64,64,64,sceneEdge.data(),64,64,64,0,0);memcpy(displayEdge.data(),sceneEdge.data(),4096);FrameCopied();CaptureFinalFrame(displayEdge.data(),64,64,64);FramePresented();
                glViewport(0,0,128,128);lighting=g_worldFrame && PresentWorld(renderer,*g_worldFrame) && lighting;BYTE lit[4]={};
                renderer.api.BindFramebuffer(FBO,renderer.worldFbo);glReadPixels(73,55,1,1,GL_RGBA,GL_UNSIGNED_BYTE,lit);renderer.api.BindFramebuffer(FBO,0);
                lighting=lighting && lit[0]==255 && abs(lit[1]-120)<=1 && lit[2]==0;
                printf("Skeletal light GAF: rawAndRleBrightnessPreserveNativeUnderlayWithoutCpuRecoveryOrReadbackAndInvalidRowsRemainStock=%u rgb=%u,%u,%u\n",lighting,lit[0],lit[1],lit[2]);
                regionRecovery=regionRecovery && lighting;
                g_worldFrame.reset();g_pendingFrame.reset();memset(sceneEdge.data(),3,sceneEdge.size());InterlockedExchange(&g_backendGood,1);InterlockedExchange(&g_forceCPU,0);
                g_tracking.active=false;g_frameOmitted=false;FrameComposing(sceneEdge.data(),64,64,64);BeginSubject(&identities[0]);bool recovered=AdmitReplacement(Unit(actor),sceneEdge.data(),64,64,64,field,32,32);EndSubject();
                recovered=CaptureWorldSprite(sceneEdge.data(),64,field,34,34,4,4,raw,0,false,false,lights,false,true) && recovered;
                SetSoftwareRegionRecovery(+[](const void* identity,const RECT& bounds){if(!ReplaySoftware(identity,recoveryDraw,recoveryContexts[0],true,&bounds))throw 1;});SetSoftwareRecovery(RecoverSoftwareLayers);
                RECT hit={36,36,37,37};ObserveConservativeWrite(sceneEdge.data(),64,hit);recovered=sceneEdge[36*64+36]==7 && recovered;
                printf("Skeletal light recovery: indexedLhtRowAppliedInPainterOrderBeforeLaterStockWrite=%u\n",recovered);regionRecovery=regionRecovery && recovered;
                SetSoftwareRecovery(nullptr);SetSoftwareRegionRecovery(nullptr);
            }
            {
                g_worldFrame.reset();g_pendingFrame.reset();memset(sceneEdge.data(),3,sceneEdge.size());InterlockedExchange(&g_backendGood,1);InterlockedExchange(&g_forceCPU,0);
                g_tracking.active=false;g_frameOmitted=false;FrameComposing(sceneEdge.data(),64,64,64);bool effect=CaptureEffect(Unit(actor),sceneEdge.data(),64,field,32,32);
                effect=effect && g_layers.size()==1 && g_layers[0].effect && g_layers[0].cpuSkipped && g_layers[0].softwareMask.empty() && sceneEdge[36*64+36]==3;
                FrameLocked(displayEdge.data(),64,64,64);ObserveFrameCopy(displayEdge.data(),64,64,64,sceneEdge.data(),64,64,64,0,0);memcpy(displayEdge.data(),sceneEdge.data(),4096);FrameCopied();CaptureFinalFrame(displayEdge.data(),64,64,64);FramePresented();
                glViewport(0,0,128,128);effect=g_worldFrame && PresentWorld(renderer,*g_worldFrame) && effect;BYTE pixel[4]={};renderer.api.BindFramebuffer(FBO,renderer.worldFbo);glReadPixels(73,55,1,1,GL_RGBA,GL_UNSIGNED_BYTE,pixel);renderer.api.BindFramebuffer(FBO,0);
                effect=effect && pixel[0]==200 && pixel[1]==80 && pixel[2]==0;
                g_worldFrame.reset();g_pendingFrame.reset();memset(sceneEdge.data(),3,sceneEdge.size());InterlockedExchange(&g_backendGood,1);InterlockedExchange(&g_forceCPU,0);
                g_tracking.active=false;g_frameOmitted=false;FrameComposing(sceneEdge.data(),64,64,64);effect=CaptureEffect(Unit(actor),sceneEdge.data(),64,field,32,32) && effect;
                SetSoftwareRegionRecovery(+[](const void*,const RECT&){throw 1;});SetSoftwareRecovery(RecoverSoftwareLayers);
                RECT hit={36,36,37,37};ObserveConservativeWrite(sceneEdge.data(),64,hit);effect=sceneEdge[36*64+36]==2 && effect;sceneEdge[36*64+36]=5;RejectCandidate("synthetic-effect-omit-recover-ui");
                effect=effect && sceneEdge[35*64+35]==2 && sceneEdge[36*64+36]==5 && sceneEdge[15*64+15]==3;
                printf("Skeletal weapon effects: standaloneNativeModelNoCpuVertexOrRasterWorkUntilOwnedRecoveryLaterUiWins=%u rgb=%u,%u,%u\n",effect,pixel[0],pixel[1],pixel[2]);regionRecovery=regionRecovery && effect;
                SetSoftwareRecovery(nullptr);SetSoftwareRegionRecovery(nullptr);
            }
            {
                g_worldFrame.reset();g_pendingFrame.reset();memset(sceneEdge.data(),3,sceneEdge.size());InterlockedExchange(&g_backendGood,1);InterlockedExchange(&g_forceCPU,0);
                g_tracking.active=false;g_frameOmitted=false;FrameComposing(sceneEdge.data(),64,64,64);BeginSubject(&identities[0]);
                bool owned=AdmitReplacement(Unit(actor),sceneEdge.data(),64,64,64,field,32,32);EndSubject();
                SetSoftwareRegionRecovery(+[](const void* identity,const RECT& bounds){if(!ReplaySoftware(identity,nullptr,nullptr,true,&bounds))throw 1;});SetSoftwareRecovery(RecoverSoftwareLayers);
                RECT hit={36,36,37,37};ObserveConservativeWrite(sceneEdge.data(),64,hit);
                owned=owned && sceneEdge[36*64+36]==2 && sceneEdge[35*64+35]==3;
                sceneEdge[36*64+36]=5;RejectCandidate("synthetic-owned-unit-recovery-no-engine");
                owned=owned && sceneEdge[35*64+35]==2 && sceneEdge[36*64+36]==5 && sceneEdge[15*64+15]==3;
                printf("Skeletal owned unit recovery: regionThenFullAbandonPreserveLaterUiWithoutEngineCallbacksOrSharedScratch=%u\n",owned);
                regionRecovery=regionRecovery && owned;SetSoftwareRecovery(nullptr);SetSoftwareRegionRecovery(nullptr);
            }
            {
                auto reset=[&](){g_worldFrame.reset();g_pendingFrame.reset();memset(sceneEdge.data(),3,sceneEdge.size());InterlockedExchange(&g_backendGood,1);InterlockedExchange(&g_forceCPU,0);g_tracking.active=false;g_frameOmitted=false;FrameComposing(sceneEdge.data(),64,64,64);};
                Unit body=actor;auto bodyPose=std::make_shared<GpuModels::Instance>(*actor.skinned);for(auto& piece:bodyPose->current.pieces)piece.flags|=2;body.skinned=bodyPose;body.palette[0]=0;body.palette[7]=0x00640000;body.rasterScale=body.rasterScaleY=4;
                Unit shadow=body;auto shadowPose=std::make_shared<GpuModels::Instance>(*bodyPose);shadowPose->shadow=true;shadowPose->lit=false;shadowPose->constructing=false;shadowPose->waterMode=0;shadowPose->waterCut=shadowPose->digCut=-1;shadow.skinned=shadowPose;shadow.opacity=.5f;shadow.rasterScale=shadow.rasterScaleY=2;
                auto blend=std::make_shared<std::vector<BYTE>>(65536);for(unsigned s=0;s<256;++s)for(unsigned d=0;d<256;++d)(*blend)[s*256+d]=s==0?7:static_cast<BYTE>(d);shadow.blend=blend;
                auto pair=[&](){reset();BeginSubject(&identities[0]);bool good=AdmitReplacement(Unit(body),sceneEdge.data(),64,64,64,field,32,32);good=CaptureEffect(Unit(shadow),sceneEdge.data(),64,field,37,32,true) && good;EndSubject();return good;};
                bool shadows=pair() && g_layers.size()==2 && g_layers[0].effect && g_layers[0].unit->skinned->shadow && g_layers[1].counted && sceneEdge[36*64+43]==3;
                FrameLocked(displayEdge.data(),64,64,64);ObserveFrameCopy(displayEdge.data(),64,64,64,sceneEdge.data(),64,64,64,0,0);memcpy(displayEdge.data(),sceneEdge.data(),4096);FrameCopied();CaptureFinalFrame(displayEdge.data(),64,64,64);FramePresented();glViewport(0,0,128,128);
                unsigned uploads=GpuModels::GeometryUploads();shadows=g_worldFrame && PresentWorld(renderer,*g_worldFrame) && shadows;BYTE under[4]={},surface[4]={};renderer.api.BindFramebuffer(FBO,renderer.worldFbo);glReadPixels(87,55,1,1,GL_RGBA,GL_UNSIGNED_BYTE,under);glReadPixels(73,55,1,1,GL_RGBA,GL_UNSIGNED_BYTE,surface);renderer.api.BindFramebuffer(FBO,0);
                unsigned allocations=renderer.scratchAllocations;for(unsigned n=0;n<10;++n)shadows=PresentWorld(renderer,*g_worldFrame) && shadows;
                shadows=shadows && under[0]==0 && abs(under[2]-100)<=1 && surface[0]==200 && surface[1]==80 && GpuModels::GeometryUploads()==uploads && renderer.scratchAllocations==allocations;
                shadows=pair() && shadows;SetSoftwareRegionRecovery(+[](const void* identity,const RECT& bounds){if(!ReplaySoftware(identity,nullptr,nullptr,true,&bounds))throw 1;});SetSoftwareRecovery(RecoverSoftwareLayers);
                RECT hit={43,36,44,37};ObserveConservativeWrite(sceneEdge.data(),64,hit);shadows=sceneEdge[36*64+43]==7 && shadows;sceneEdge[36*64+43]=5;RejectCandidate("synthetic-native-shadow-whole-draw-recovery");shadows=shadows && sceneEdge[35*64+35]==2 && sceneEdge[36*64+43]==5 && sceneEdge[35*64+43]==7;
                SetSoftwareRegionRecovery(nullptr);SetSoftwareRecovery(nullptr);printf("Native whole group: gpuShadowBeforeBodyCpuPlanesAbsentSharedGeometrySeparateAaTargetsNoWarmAllocationsAndIndexedRecoveryUiOrder=%u shadowRGB=%u,%u,%u\n",shadows,under[0],under[1],under[2]);regionRecovery=regionRecovery && shadows;
            }
            {
                auto reset=[&](){g_worldFrame.reset();g_pendingFrame.reset();memset(sceneEdge.data(),3,sceneEdge.size());InterlockedExchange(&g_backendGood,1);InterlockedExchange(&g_forceCPU,0);g_tracking.active=false;g_frameOmitted=false;FrameComposing(sceneEdge.data(),64,64,64);};
                reset();BeginSubject(&identities[0]);Unit cloak=actor;cloak.opacity=.5f;cloak.blend=std::make_shared<const std::vector<BYTE>>(65536,3);
                bool lines=AdmitReplacement(std::move(cloak),sceneEdge.data(),64,64,64,field,32,32);EndSubject();if(!lines || g_layers.empty()){printf("LINE-TEST admission failed ready=%u force=%ld\n",g_candidateReady,g_forceCPU);return 3;}auto before=g_layers[0].mask;
                DWORD palette[256];memcpy(palette,actor.palette,sizeof(palette));palette[4]=0x0000C800;
                lines=CaptureSelectionLine(sceneEdge.data(),64,field,5,7,53,38,4,palette) && lines;
                printf("LINE-TEST captured=%u layers=%u\n",lines,static_cast<unsigned>(g_layers.size()));
                lines=lines && g_layers.size()==2 && g_layers[0].mask==before && g_layers[0].softwareMask.empty() && sceneEdge[36*64+36]==3;
                FrameLocked(displayEdge.data(),64,64,64);ObserveFrameCopy(displayEdge.data(),64,64,64,sceneEdge.data(),64,64,64,0,0);memcpy(displayEdge.data(),sceneEdge.data(),4096);FrameCopied();CaptureFinalFrame(displayEdge.data(),64,64,64);FramePresented();
                glViewport(0,0,128,128);lines=g_worldFrame && PresentWorld(renderer,*g_worldFrame) && lines;
                std::vector<BYTE> pixels(128*128*4);renderer.api.BindFramebuffer(FBO,renderer.worldFbo);glReadPixels(0,0,128,128,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());renderer.api.BindFramebuffer(FBO,0);
                auto partial=[&](){unsigned n=0;for(int y=80;y<116;++y)for(int x=10;x<54;++x){BYTE g=pixels[(y*128+x)*4+1];if(g>0 && g<200)++n;}return n;};unsigned smoothEdges=partial();
                if(!g_worldFrame || g_worldFrame->layers.size()<2){printf("LINE-TEST final frame missing\n");return 3;}
                WorldFrame hard=*g_worldFrame;auto hardLine=std::make_shared<Unit>(*hard.layers[1].unit);hardLine->rasterScale=hardLine->rasterScaleY=1;hard.layers[1].unit=hardLine;
                lines=PresentWorld(renderer,hard) && lines;renderer.api.BindFramebuffer(FBO,renderer.worldFbo);glReadPixels(0,0,128,128,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());renderer.api.BindFramebuffer(FBO,0);
                lines=lines && smoothEdges>0 && partial()==0;
                reset();lines=CaptureSelectionLine(sceneEdge.data(),64,field,5,7,53,38,4,palette) && lines;
                SetSoftwareRegionRecovery(+[](const void*,const RECT&){throw 1;});SetSoftwareRecovery(RecoverSoftwareLayers);RejectCandidate("synthetic-selection-owned-fallback");
                lines=lines && sceneEdge[7*64+5]==4 && sceneEdge[6*64+5]==3;SetSoftwareRegionRecovery(nullptr);SetSoftwareRecovery(nullptr);
                printf("Selection lines: nativeAAOffComparedWithFilteredCoverageNoCloakedModelMaskOrRecoveryAndOwnedFallback=%u partialEdgePixels=%u\n",lines,smoothEdges);
                // R93 regression: a LineStyle layer captured FIRST (e.g. Shift+build order lines)
                // must never zero out the stock base framebuffer palette.
                reset();
                bool lineFirst=CaptureSelectionLineRgba(sceneEdge.data(),64,field,5,7,53,38,4,palette[4]);
                BeginSubject(&identities[0]);Unit bodyAfterLine=actor;
                lineFirst=AdmitReplacement(std::move(bodyAfterLine),sceneEdge.data(),64,64,64,field,32,32) && lineFirst;EndSubject();
                FrameLocked(displayEdge.data(),64,64,64);ObserveFrameCopy(displayEdge.data(),64,64,64,sceneEdge.data(),64,64,64,0,0);memcpy(displayEdge.data(),sceneEdge.data(),4096);FrameCopied();CaptureFinalFrame(displayEdge.data(),64,64,64);FramePresented();
                glViewport(0,0,128,128);lineFirst=g_worldFrame && g_worldFrame->layers.size()==2 && g_worldFrame->layers[0].hasLineRgba && PresentWorld(renderer,*g_worldFrame) && lineFirst;
                BYTE bgAfterLine[4]={};renderer.api.BindFramebuffer(FBO,renderer.worldFbo);glReadPixels(2,125,1,1,GL_RGBA,GL_UNSIGNED_BYTE,bgAfterLine);renderer.api.BindFramebuffer(FBO,0);
                lineFirst=lineFirst && bgAfterLine[0]==0 && bgAfterLine[1]==0 && bgAfterLine[2]>=195;
                printf("Line-first base palette: preserved=%u bgRGB=%u,%u,%u\n",lineFirst,bgAfterLine[0],bgAfterLine[1],bgAfterLine[2]);
                // R108 regression: whiteboard drawlines captured on the display surface
                // must render natively on top of hardware buildings without punching
                // bounding-box holes into building masks, mask under later UI overlays,
                // restore to display only on CPU recovery, and fall back to diagonal-only masking.
                bool wbCapture=false,wbMask=false,wbRender=false,wbRecover=false,wbFallback=false;
                {
                    reset();
                    BeginSubject(&identities[0]);Unit wbBody=actor;
                    const bool admitted=AdmitReplacement(std::move(wbBody),sceneEdge.data(),64,64,64,field,32,32);EndSubject();
                    auto savedBodyMask=g_layers.empty()?OwnershipMask{}:g_layers[0].mask;
                    FrameLocked(displayEdge.data(),64,64,64);
                    ObserveFrameCopy(displayEdge.data(),64,64,64,sceneEdge.data(),64,64,64,0,0);
                    memcpy(displayEdge.data(),sceneEdge.data(),4096);
                    FrameCopied();
                    const RECT wbClip={0,0,64,64};
                    wbCapture=admitted && CaptureDisplayLine(displayEdge.data(),64,wbClip,24,24,42,42,4,false) &&
                        g_layers.size()==2 && g_layers[0].mask==savedBodyMask && g_layers[1].displayOnly;
                    RECT uiOver={32,32,33,33};
                    ObserveDisplayOverwrite(uiOver);
                    wbMask=wbCapture && g_layers[1].mask[(32-g_layers[1].rect.top)*g_layers[1].unit->width+(32-g_layers[1].rect.left)]==0 &&
                        g_layers[1].mask[(24-g_layers[1].rect.top)*g_layers[1].unit->width+(24-g_layers[1].rect.left)]==255;
                    CaptureFinalFrame(displayEdge.data(),64,64,64);FramePresented();
                    glViewport(0,0,128,128);
                    wbRender=wbMask && g_worldFrame && g_worldFrame->layers.size()==2 && PresentWorld(renderer,*g_worldFrame);
                    // Verify CPU recovery restores displayOnly line into displayEdge without modifying sceneEdge.
                    reset();
                    BeginSubject(&identities[0]);Unit wbRecBody=actor;
                    const bool recAdmitted=AdmitReplacement(std::move(wbRecBody),sceneEdge.data(),64,64,64,field,32,32);EndSubject();
                    FrameLocked(displayEdge.data(),64,64,64);
                    ObserveFrameCopy(displayEdge.data(),64,64,64,sceneEdge.data(),64,64,64,0,0);
                    memcpy(displayEdge.data(),sceneEdge.data(),4096);
                    FrameCopied();
                    const bool recCaptured=recAdmitted && CaptureDisplayLine(displayEdge.data(),64,wbClip,24,24,42,42,4,false);
                    SetSoftwareRegionRecovery(+[](const void*,const RECT&){});
                    SetSoftwareRecovery(RecoverSoftwareLayers);
                    RejectCandidate("synthetic-whiteboard-display-line-recovery");
                    SetSoftwareRegionRecovery(nullptr);SetSoftwareRecovery(nullptr);
                    wbRecover=recCaptured && displayEdge[24*64+24]==4 && displayEdge[42*64+42]==4 &&
                        sceneEdge[24*64+24]==3 && sceneEdge[42*64+42]==3;
                    // Verify ObserveLineWrite fallback erases only diagonal pixels, never off-diagonal corners.
                    reset();
                    BeginSubject(&identities[0]);Unit wbFbBody=actor;
                    const bool fbAdmitted=AdmitReplacement(std::move(wbFbBody),sceneEdge.data(),64,64,64,field,32,32);EndSubject();
                    FrameLocked(displayEdge.data(),64,64,64);
                    ObserveFrameCopy(displayEdge.data(),64,64,64,sceneEdge.data(),64,64,64,0,0);
                    memcpy(displayEdge.data(),sceneEdge.data(),4096);
                    FrameCopied();
                    ObserveLineWrite(displayEdge.data(),64,30,30,38,38);
                    const auto& fbLayer=g_layers[0];
                    wbFallback=fbAdmitted &&
                        fbLayer.mask[(30-fbLayer.rect.top)*fbLayer.unit->width+(30-fbLayer.rect.left)]==0 &&
                        fbLayer.mask[(38-fbLayer.rect.top)*fbLayer.unit->width+(38-fbLayer.rect.left)]==0 &&
                        fbLayer.mask[(30-fbLayer.rect.top)*fbLayer.unit->width+(38-fbLayer.rect.left)]==255 &&
                        fbLayer.mask[(38-fbLayer.rect.top)*fbLayer.unit->width+(30-fbLayer.rect.left)]==255;
                }
                // R109 regression: zero-unit frame must still capture & smooth whiteboard drawlines on GPU.
                bool wbZeroUnit=false;
                {
                    reset();
                    FrameLocked(displayEdge.data(),64,64,64);
                    ObserveFrameCopy(displayEdge.data(),64,64,64,sceneEdge.data(),64,64,64,0,0);
                    memcpy(displayEdge.data(),sceneEdge.data(),4096);
                    FrameCopied();
                    const RECT wbClip={0,0,64,64};
                    wbZeroUnit=!g_candidateReady && g_layers.empty() &&
                        CaptureDisplayLine(displayEdge.data(),64,wbClip,8,10,50,40,4,false) &&
                        g_candidateReady && g_layers.size()==1 && g_layers[0].unit->rasterScale>=2;
                    CaptureFinalFrame(displayEdge.data(),64,64,64);FramePresented();
                    glViewport(0,0,128,128);
                    wbZeroUnit=wbZeroUnit && g_worldFrame && g_worldFrame->layers.size()==1 && PresentWorld(renderer,*g_worldFrame);
                    if(wbZeroUnit)
                    {
                        std::vector<BYTE> zpix(128*128*4);
                        renderer.api.BindFramebuffer(FBO,renderer.worldFbo);
                        glReadPixels(0,0,128,128,GL_RGBA,GL_UNSIGNED_BYTE,zpix.data());
                        renderer.api.BindFramebuffer(FBO,0);
                        unsigned smooth=0;
                        for(int y=44;y<112;++y)for(int x=12;x<104;++x){BYTE g=zpix[(y*128+x)*4+1];if(g>0 && g<200)++smooth;}
                        wbZeroUnit=smooth>0 && zpix[(125*128+2)*4+2]>=195;
                    }
                }
                const bool wbLines=wbCapture && wbMask && wbRender && wbRecover && wbFallback && wbZeroUnit;
                printf("Whiteboard display lines R109: all=%u capture=%u uiMask=%u render=%u recover=%u fallback=%u zeroUnit=%u\n",wbLines,wbCapture,wbMask,wbRender,wbRecover,wbFallback,wbZeroUnit);
                regionRecovery=regionRecovery && lines && lineFirst && wbLines;

                auto mesh=ModelCapture::PreviewMesh({{{1.25f,0,-1.3f},{9.4f,0,-3.1f},{8.6f,0,-11.7f},{.8f,0,-9.2f}}});
                // Model-space sweep depth can run on X or Y after a cardinal
                // rotation. Exercise both in the shader and its indexed recovery.
                auto sweepCheck=[&](bool vertical)
                {
                    const float dx=vertical?1.f:255.f,dy=vertical?255.f:1.f;
                    auto sweepMesh=ModelCapture::PreviewMesh({{
                        {{2,0,-2},1},{{14,0,-2},dx},{{14,0,-14},255},{{2,0,-14},dy}
                    }});
                    GpuModels::Instance sweep;
                    sweep.mesh=sweepMesh;sweep.current.pieces.resize(1);sweep.constructing=true;
                    sweep.nanoThreshold=-118.f;sweep.nanoColors={{-2,250,-2}};sweep.wireIndex=160;
                    DWORD colors[256]={};colors[250]=0x00FFFFFF;colors[160]=0x0000C800;
                    glViewport(0,0,16,16);glDisable(GL_SCISSOR_TEST);glClearColor(0,0,0,0);glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
                    if(!GpuModels::Draw(sweep,16,16,0,0,0,0,colors,{}, {},1.f))return false;
                    BYTE lit[4]={},empty[4]={};
                    glReadPixels(vertical?5:7,vertical?7:5,1,1,GL_RGBA,GL_UNSIGNED_BYTE,lit);
                    glReadPixels(vertical?5:11,vertical?11:5,1,1,GL_RGBA,GL_UNSIGNED_BYTE,empty);
                    std::vector<BYTE> indices(256,0);std::vector<float> depth(256,-1e30f);
                    return lit[0]==255 && empty[0]==0 &&
                        GpuModels::RecoverIndexed(sweep,16,16,0,0,0,0,{},indices,depth,RECT{0,0,16,16}) &&
                        indices[(vertical?7:5)*16+(vertical?5:7)]==250 &&
                        indices[(vertical?11:5)*16+(vertical?5:11)]==0;
                };
                bool sweep=sweepCheck(false) && sweepCheck(true);
                printf("R54 ghost sweep: GPU and indexed recovery follow two cardinal axes=%u\n",sweep);
                auto instance=std::make_shared<GpuModels::Instance>();instance->mesh=mesh;instance->current.pieces.resize(1);GpuModels::Construction(*instance,.99f,0,0);instance->nanoColors={{-2,-2,-2}};instance->wireIndex=160;
                Unit wire=actor;wire.skinned=instance;wire.key=0;wire.palette[160]=0x0000C800;
                glViewport(0,0,64,64);glDisable(GL_SCISSOR_TEST);glClearColor(0,0,0,0);glClear(GL_COLOR_BUFFER_BIT);
                bool preview=sweep && mesh && Present(renderer,wire,991501,false);std::vector<BYTE> image(64*64*4);glReadPixels(0,0,64,64,GL_RGBA,GL_UNSIGNED_BYTE,image.data());unsigned visible=0,filtered=0;
                for(size_t at=0;at<image.size();at+=4){if(image[at+1])++visible;if(image[at+1]>0 && image[at+1]<200)++filtered;}
                preview=preview && visible>0 && filtered>0;
                reset();preview=BeginPreview(Unit(wire),&identities[1],20,20,RECT{0,0,64,64}) && preview;BYTE source[4]={0,4,4,0};
                preview=CapturePreviewImage(sceneEdge.data(),64,field,20,20,2,2,source,0,false) && preview;EndPreview();preview=preview && sceneEdge[20*64+21]==3 && g_layers[0].cpuSkipped;
                SetSoftwareRegionRecovery(+[](const void*,const RECT&){throw 1;});SetSoftwareRecovery(RecoverSoftwareLayers);RejectCandidate("synthetic-preview-omitted-image-recovery");
                preview=preview && sceneEdge[20*64+21]==4 && sceneEdge[20*64+20]==3;SetSoftwareRegionRecovery(nullptr);SetSoftwareRecovery(nullptr);
                printf("Ghost preview: actualPreviewMeshNonKeyDepthPrepassVisibleFilteredWireCpuBlitsOmittedAndOwnedRecovery=%u visible=%u filtered=%u\n",preview,visible,filtered);
                regionRecovery=regionRecovery && preview;
                reset();BeginSubject(&identities[0]);bool late=AdmitReplacement(Unit(actor),sceneEdge.data(),64,64,64,field,32,32);EndSubject();
                FrameLocked(displayEdge.data(),64,64,64);ObserveFrameCopy(displayEdge.data(),64,64,64,sceneEdge.data(),64,64,64,0,0);memcpy(displayEdge.data(),sceneEdge.data(),4096);FrameCopied();
                late=!BeginPreview(Unit(wire),&identities[1],20,20,RECT{0,0,64,64},sceneEdge.data(),64) && late;
                late=BeginPreview(Unit(wire),&identities[1],20,20,RECT{0,0,64,64},displayEdge.data(),64) && late;
                late=CapturePreviewImage(displayEdge.data(),64,field,20,20,2,2,source,0,false) && late;EndPreview();
                CaptureFinalFrame(displayEdge.data(),64,64,64);FramePresented();late=late && g_worldFrame && g_worldFrame->layers.size()==2 && g_worldFrame->layers.back().preview && g_worldFrame->indices[20*64+21]==3 && PresentWorld(renderer,*g_worldFrame);
                printf("Ghost preview target: lateDisplayCopyNativeWireAndForeignTargetRefusal=%u\n",late);regionRecovery=regionRecovery && late;
                WorldFrame swarm=*completeRetainedFrame;swarm.width=swarm.height=64;swarm.frame=991502;swarm.indices.assign(4096,3);swarm.layers.clear();swarm.backgroundPrepared=true;
                auto spriteUnit=std::make_shared<Unit>(actor);spriteUnit->width=spriteUnit->height=16;std::vector<std::shared_ptr<const Sprite>> ownedSprites;
                for(unsigned n=0;n<600;++n)
                {
                    BYTE indexed[256];memset(indexed,4,sizeof(indexed));indexed[0]=static_cast<BYTE>(n);indexed[1]=static_cast<BYTE>(n>>8);
                    auto image=OwnSprite(16,16,1,indexed,false);ownedSprites.push_back(image);Layer layer;layer.unit=spriteUnit;layer.sprite=image;layer.rect={static_cast<LONG>((n%16)*4),static_cast<LONG>(((n/16)%16)*4),static_cast<LONG>((n%16)*4+16),static_cast<LONG>(((n/16)%16)*4+16)};layer.mask.assign(256,255);layer.background.assign(256,3);swarm.layers.push_back(std::move(layer));
                }
                static_cast<Layer&>(swarm)=swarm.layers[0];glViewport(0,0,64,64);bool sprites=PresentWorld(renderer,swarm);
                for(unsigned n=0;n<600;++n){BYTE indexed[256];memset(indexed,4,sizeof(indexed));indexed[0]=static_cast<BYTE>(n);indexed[1]=static_cast<BYTE>(n>>8);sprites=OwnSprite(16,16,1,indexed,false)==ownedSprites[n] && sprites;}
                LARGE_INTEGER freq;QueryPerformanceFrequency(&freq);std::vector<double> maskedTimes,fullTimes,legacyTimes;
                auto timeSprites=[&](bool masked){g_testSpriteMasks=masked;glFinish();LARGE_INTEGER a,b;QueryPerformanceCounter(&a);sprites=PresentWorld(renderer,swarm) && sprites;glFinish();QueryPerformanceCounter(&b);return (b.QuadPart-a.QuadPart)*1000.0/freq.QuadPart;};
                timeSprites(true);timeSprites(false);unsigned uploads=renderer.spriteUploads,atlasUploads=renderer.atlasUploads,redundantMasks=renderer.spriteMaskUploads;
                for(unsigned n=0;n<7;++n){maskedTimes.push_back(timeSprites(true));g_testNoSpriteAtlas=true;legacyTimes.push_back(timeSprites(false));g_testNoSpriteAtlas=false;fullTimes.push_back(timeSprites(false));}
                unsigned optimizedBefore=renderer.spriteMaskUploads;timeSprites(false);unsigned optimizedMasks=renderer.spriteMaskUploads-optimizedBefore;
                sprites=renderer.spriteUploads==uploads && renderer.atlasUploads==atlasUploads && renderer.spriteMaskUploads-redundantMasks>=600 && optimizedMasks==0 && renderer.spriteDraws==1 && renderer.atlasQuads==600 && sprites;
                std::vector<BYTE> maskOutput(64*64*4),fullOutput(maskOutput.size());timeSprites(true);renderer.api.BindFramebuffer(FBO,renderer.worldFbo);glReadPixels(0,0,64,64,GL_RGBA,GL_UNSIGNED_BYTE,maskOutput.data());renderer.api.BindFramebuffer(FBO,0);timeSprites(false);renderer.api.BindFramebuffer(FBO,renderer.worldFbo);glReadPixels(0,0,64,64,GL_RGBA,GL_UNSIGNED_BYTE,fullOutput.data());renderer.api.BindFramebuffer(FBO,0);
                sprites=sprites && maskOutput==fullOutput;std::sort(maskedTimes.begin(),maskedTimes.end());std::sort(fullTimes.begin(),fullTimes.end());std::sort(legacyTimes.begin(),legacyTimes.end());g_testSpriteMasks=false;
                printf("Sprite swarm: sixHundredUniqueOwnedFramesReuseCpuAndGpuCacheFullMasksNeedNoUploadAndPixelParity=%u extraFrameTextureUploads=%u fullMaskUploads=%u forcedMaskMedianMs=%.3f legacyFullMaskMedianMs=%.3f atlasMedianMs=%.3f spriteDraws=%u atlasQuads=%u includesGpuCompletion=1 syntheticOnly=1\n",sprites,renderer.spriteUploads-uploads,optimizedMasks,maskedTimes[3],legacyTimes[3],fullTimes[3],renderer.spriteDraws,renderer.atlasQuads);
#include "../../tools/sprite-atlas-checks.inl"
#include "../../tools/effect-atlas-checks.inl"
#include "../../tools/renderer-workload-checks.inl"
#include "../../tools/renderer-cpu-checks.inl"
#include "../../tools/renderer-r27-checks.inl"
#include "../../tools/renderer-r28-checks.inl"
#include "../../tools/renderer-r29-checks.inl"
#include "../../tools/renderer-r30-checks.inl"
#include "../../tools/renderer-r31-checks.inl"
#include "../../tools/renderer-r32-checks.inl"
#include "../../tools/renderer-stock-nano-checks.inl"
#include "../../tools/renderer-motion-checks.inl"
#include "../../tools/renderer-r38-checks.inl"
#include "../../tools/renderer-r39-checks.inl"
#include "../../tools/renderer-r41-checks.inl"
#include "../../tools/renderer-recovery-copy-r46-checks.inl"
#include "../../tools/renderer-base-r45-checks.inl"
#include "../../tools/renderer-r43-checks.inl"
#include "../../tools/renderer-context-r42-checks.inl"
#include "../../tools/capture-byte-checks.inl"
#include "../../tools/renderer-capacity-checks.inl"
                regionRecovery=regionRecovery && sprites;
            }
            {
                g_stockPolygonKernel=PaintSolidPolygonFixture;
                auto fixture=[&]()
                {
                    g_tracking.active=false;g_frameOmitted=false;g_worldFrame.reset();g_pendingFrame.reset();
                    g_armed=g_sceneHardware=g_backendGood=g_allUnits=g_world=1;g_forceCPU=0;
                    std::fill(sceneEdge.begin(),sceneEdge.end(),BYTE(3));
                    FrameComposing(sceneEdge.data(),64,64,64);
                    BeginSubject(&identities[0]);
                    Unit body=actor;body.palette[4]=0x0000C800;body.palette[5]=0x00DD0000;
                    bool accepted=AdmitReplacement(std::move(body),sceneEdge.data(),64,64,64,field,32,32);
                    EndSubject();return accepted;
                };
                bool queued=fixture();
                NativeStockDraws::Target target{64,64,64,sceneEdge.data(),{},field,0};
                LONG first[]={33,33,43,33,43,43,33,43},second[]={36,36,40,36,40,40,36,40};
                DWORD args[]={0,reinterpret_cast<DWORD>(&target),reinterpret_cast<DWORD>(first),4,4};
                queued=queued && CaptureStockPolygon(args);
                args[2]=reinterpret_cast<DWORD>(second);args[4]=5;
                queued=queued && CaptureStockPolygon(args) && g_layers.size()==3 &&
                    !g_layers.back().sprite->polygon->painted && sceneEdge[37*64+37]==3;
                second[0]=0; // The caller's borrowed array must no longer be consulted.
                FrameLocked(displayEdge.data(),64,64,64);
                ObserveFrameCopy(displayEdge.data(),64,64,64,sceneEdge.data(),64,64,64,0,0);
                memcpy(displayEdge.data(),sceneEdge.data(),4096);FrameCopied();
                CaptureFinalFrame(displayEdge.data(),64,64,64);FramePresented();
                glViewport(0,0,64,64);
                const unsigned published=g_worldFrame?g_worldFrame->queuedPolygons:0;
                bool composed=queued && published==2 && PresentWorld(renderer,*g_worldFrame);
                BYTE earlier[4]{},later[4]{};
                if(composed)
                {
                    renderer.api.BindFramebuffer(FBO,renderer.worldFbo);
                    glReadPixels(35,64-1-35,1,1,GL_RGBA,GL_UNSIGNED_BYTE,earlier);
                    glReadPixels(37,64-1-37,1,1,GL_RGBA,GL_UNSIGNED_BYTE,later);
                    renderer.api.BindFramebuffer(FBO,0);
                    composed=earlier[1]==200 && later[2]==221;
                }
                bool fallback=fixture();
                args[2]=reinterpret_cast<DWORD>(first);args[3]=5;args[4]=4;
                fallback=fallback && !CaptureStockPolygon(args);
                args[3]=4;fallback=fallback && CaptureStockPolygon(args) && sceneEdge[35*64+35]==3;
                SetSoftwareRecovery(RecoverSoftwareLayers);
                SetSoftwareRegionRecovery(+[](const void* identity,const RECT& bounds)
                {if(!ReplaySoftware(identity,nullptr,nullptr,true,&bounds))throw 1;});
                RejectCandidate("synthetic-queued-polygon-stock-fallback");
                SetSoftwareRecovery(nullptr);
                SetSoftwareRegionRecovery(nullptr);
                fallback=fallback && sceneEdge[35*64+35]==4 && !HasCandidate();
                g_stockPolygonKernel=nullptr;
                printf("R72 ordered solid polygons: originalBaseKept=%u gpuPainterOrderAndOwnedCoordinates=%u indexedRecoveryAndUnsupportedFallback=%u\n",queued,composed,fallback);
                if(!composed || !fallback)printf("R72 fixture detail: packet=%u earlierRGB=%u/%u/%u laterRGB=%u/%u/%u stockIndex=%u\n",
                    published,earlier[0],earlier[1],earlier[2],later[0],later[1],later[2],sceneEdge[35*64+35]);
                if(!queued || !composed || !fallback)return 4;
            }
            g_worldFrame=completeRetainedFrame;g_worldAt=GetTickCount();InterlockedExchange(&g_consumedFrame,static_cast<LONG>(g_worldFrame->frame)-1);InterlockedExchange(&g_backendGood,1);InterlockedExchange(&g_forceCPU,0);
            g_tracking.active=false;g_frameOmitted=false;FrameComposing(sceneEdge.data(),64,64,64);retainedSkip=!WantsUnit("ARMTSHIP",&identities[0]) && OmitRetainedFrameModel() && OmitRetainedWorldSprite(sceneEdge.data(),64) && !OmitRetainedWorldSprite(displayEdge.data(),64);
            InterlockedExchange(&g_forceCPU,1);retainedSkip=retainedSkip && !OmitRetainedFrameModel() && !OmitRetainedWorldSprite(sceneEdge.data(),64);InterlockedExchange(&g_forceCPU,0);
            auto savedRendererFailed=g_renderer.failed;g_renderer.failed=true;InterlockedExchange(&g_displayOmitted,1);OnSwap();
            failureHold=g_skipSwap && InterlockedCompareExchange(&g_forceCPU,0,0) && !InterlockedCompareExchange(&g_backendGood,0,0);
            g_renderer.failed=savedRendererFailed;InterlockedExchange(&g_armed,1);SceneHardware(false);g_frameOmitted=false;g_tracking.active=false;FrameCopied();FramePresented();
            MarkOmittedBase();failureHold=failureHold && !DrainCPUResume(); // A new native generation invalidates an older CPU acknowledgement.
            g_frameOmitted=false;FramePresented();OnSwap();failureHold=failureHold && g_skipSwap && DrainCPUResume();OnSwap();
            failureHold=failureHold && !g_skipSwap;SceneHardware(true);InterlockedExchange(&g_forceCPU,0);InterlockedExchange(&g_backendGood,0);
            GpuModels::AllowBatch(true);g_testClippedClear=false;InterlockedExchange(&g_allUnits,0);glViewport(0,0,16,16);
        }
        printf("Skeletal edges/cursor: clippedCanvasUniqueVisibleCountsDuplicateRestoreLateOwnedPieceRawAndRleExactOpaqueCoverage=%u batchIdenticalPixelsAndSceneChecks=%u\n",edgeCursor,batchParity);
        printf("Skeletal replacement: originalModelPixelsAbsentFromCpuBaseNativeOutputAndMaskedSoftwareRecovery=%u translatedShakeCopy=%u liveAaStorageAndGeometryReuse=%u smoothNanoPainterAndCursor=%u previewExactCoverageAndCpuGhostRemoval=%u\n",replacementChecks,translatedCopy,aaLevels,nanoChecks,previewChecks);
        printf("Skeletal failure: incompleteCpuBaseNeverSwappedAndNextStockCopyResumes=%u\n",failureHold);
        printf("Skeletal regions: cachedSoftwareOpaqueCoverageConservativeEffectsAndInterleavedNanoPainterRecovery=%u\n",regionRecovery);
        printf("Skeletal retained frame: cachedRootDrawBypassOnlyWithCompleteFreshNativeFrameAndHealthyBackend=%u\n",retainedSkip);
        printf("Skeletal factory: parentAndConstructionChildGpuCompositionCompletionAndDetachWithoutParentFallback=%u\n",factoryGroup);
        printf("Skeletal army: allTypeAdmissionReverseBackgroundRestoreOverlappingPainterOrderHiddenAndMovingDoorLocalEffectAndUnsupportedMultiBlitStaticGeometryReuse=%u\n",skeletalArmy);
        printf("Skeletal target: eightySubjectsVaryingCanvasesBoundedSizeClassesNoPerUnitImagesNoAllocationsAfterWarmup=%u\n",scratchReuse);
        printf("Skeletal display: finalViewportResolutionAndSubpixelDetailRetainedWithoutGeometryReupload=%u\n",displaySkeleton);
        printf("Skeletal canvas: expandedBoundsSurviveFinalCopyPatternedTerrainScaleAndNano2x2EqualColourWrite=%u\n",expandedCapture);
        printf("Native surfaces: opaqueWrongFaceColourCorrected=%u detailVisibleOnStockSurfaces=%u sharpenVisibleOnStockSurfaces=%u countsFromSamePresentedFrame=%u\n",faithfulOpaque,surfaceDetail,sharpenControl,pairedCounts);
        InterlockedExchange(&g_world,0);
        InterlockedExchange(&g_armed,0);g_selected=NULL;g_trackingThread=0;
        if(scene)VirtualFree(scene,0,MEM_RELEASE);if(display)VirtualFree(display,0,MEM_RELEASE);
        printf("Native frame: RGBA=%u coverageAA=%u stateRestore=%u cachedGPUReuse=%u transparentPaletteKey=%u opaquePaletteBlack=%u packetAdmission=%u importBounds=%u filteredPaletteAfterShade=%u premultipliedTextureEdges=%u foreignProgramAndBindings=%u ownedPacketContentInvalidation=%u unpackBufferRestore=%u foreignTimerQueryPreserved=%u framePlacementTargetAndOverlapGuards=%u compositionBeforeLockAndCopyGuards=%u liveColorReadbacks=0\n",draw&&rgb,aa,restore,reuse,alpha,black,admission,imports,filter,premultiplied,bindingsRestored,content,unpackRestored,querySafe,placement,copyBoundary);
        printf("Native world: ownedDrawLedger=%u pairedOwnedFrame=%u backgroundRemovalRGBAAndAA=%u worldStateRestore=%u equalColourDisplayWriteExclusion=%u certifiedPoseAndFootprintAdmission=%u liveColorReadbacks=0\n",ownership,framePair,worldOutput,worldState,conservative,sourceAdmission);
        printf("Native display: mappedDIBOwnedReplacement=%u\n",displayPreflight);
        printf("Native commands: spriteAndSubimagesRectangleLineCircleCopyTileFontForeignTargetUnknownAndOverflow=%u floatingStateRestore=%u inactiveX86RouterBypassFlagsAndBranch=%u presentationPacingAndBoundedFramePool=%u cursorLockSerialization=%u\n",commands,commandFloatingState,fastGate,capturePacing,cursorSerialization);
        printf("Native effects: projectedPolygonAndQuadLocalMasksKeepRemoteUnitsNativeAndStockEffectVisible=%u\n",boundedEffects);
        wglMakeCurrent(NULL,NULL);wglDeleteContext(context);ReleaseDC(window,dc);DestroyWindow(window);
        if(!regionRecovery || !retainedSkip)return 3;
        return draw && rgb && aa && restore && reuse && alpha && black && admission && imports && filter && premultiplied && bindingsRestored && content && unpackRestored && querySafe && placement && copyBoundary && ownership && framePair && worldOutput && worldState && conservative && sourceAdmission && displayPreflight && commands && commandFloatingState && fastGate && capturePacing && cursorSerialization && multiScene && multiReuse && sharedMaterials && colorOnlyPainter && materialKeyAfterShade && multiFloatingState && stockReference && nativeDetail && faithfulOpaque && surfaceDetail && sharpenControl && pairedCounts && boundedEffects && displaySkeleton && expandedCapture && skeletalArmy && scratchReuse && factoryGroup && edgeCursor && batchParity && replacementChecks && translatedCopy && aaLevels && nanoChecks && previewChecks && failureHold ? 0 : 3;
    }
    int BackendSmokeTest(const char* path)
    {
        const int width=3440,height=1440;
        HMODULE backend=LoadLibraryA(path);if(!backend){printf("Backend load failed %lu\n",GetLastError());return 4;}
        using InitializeSettingsProc=void(WINAPI*)(const char*);
        using GetSettingsProc=BOOL(WINAPI*)(TDrawDisplaySettings*,TDrawDisplaySettingsStatus*);
        using RequestSettingsProc=BOOL(WINAPI*)(const TDrawDisplaySettings*);
        auto getSettings=reinterpret_cast<GetSettingsProc>(GetProcAddress(backend,"TDrawOwnedDisplayGetSettings"));
        auto requestSettings=reinterpret_cast<RequestSettingsProc>(GetProcAddress(backend,"TDrawOwnedDisplayRequestSettings"));
        auto initializeSettings=reinterpret_cast<InitializeSettingsProc>(GetProcAddress(backend,"OwnedProbeSettingsInitialize"));
        extern HMODULE (WINAPI *g_testOpenGLModule)();
        g_testOpenGLModule=reinterpret_cast<decltype(g_testOpenGLModule)>(GetProcAddress(backend,"OwnedProbeOpenGLModule"));
        extern void WINAPI ResetTestDisplayGL();
        char ini[MAX_PATH]={};GetFullPathNameA("backend-settings-fixture.ini",MAX_PATH,ini,nullptr);
        if(initializeSettings)initializeSettings(ini);
        typedef HRESULT (WINAPI *CreateProc)(GUID*,LPDIRECTDRAW*,IUnknown*);
        auto create=reinterpret_cast<CreateProc>(GetProcAddress(backend,"DirectDrawCreate"));
        auto getDisplayStats=reinterpret_cast<TDrawDisplayGetStatistics>(GetProcAddress(backend,"TDrawOwnedBackendGetStatistics"));
        WNDCLASSA cls={};cls.style=CS_OWNDC;cls.lpfnWndProc=DefWindowProcA;cls.hInstance=GetModuleHandleA(NULL);cls.lpszClassName="TADRActualBackendSmoke";RegisterClassA(&cls);
        HWND window=CreateWindowExA(WS_EX_TOOLWINDOW,cls.lpszClassName,"TADR backend integration",WS_POPUP,-32000,-32000,width,height,NULL,NULL,cls.hInstance,NULL);
        LPDIRECTDRAW dd=nullptr;LPDIRECTDRAWSURFACE primary=nullptr,back=nullptr;LPDIRECTDRAWPALETTE palette=nullptr;
        HRESULT hr=create ? create(nullptr,&dd,nullptr) : E_FAIL;
        if(SUCCEEDED(hr))hr=dd->SetCooperativeLevel(window,DDSCL_FULLSCREEN|DDSCL_EXCLUSIVE);
        if(SUCCEEDED(hr))hr=dd->SetDisplayMode(width,height,8);
        ShowWindow(window,SW_HIDE);
        Configure();InterlockedExchange(&g_backendTest,1);
        InterlockedExchange(&g_allUnits,1);
        DDSURFACEDESC desc={};desc.dwSize=sizeof(desc);desc.dwFlags=DDSD_CAPS;desc.ddsCaps.dwCaps=DDSCAPS_PRIMARYSURFACE;
        if(SUCCEEDED(hr))hr=dd->CreateSurface(&desc,&primary,nullptr);
        desc={};desc.dwSize=sizeof(desc);desc.dwFlags=DDSD_CAPS|DDSD_WIDTH|DDSD_HEIGHT;desc.ddsCaps.dwCaps=DDSCAPS_OFFSCREENPLAIN|DDSCAPS_SYSTEMMEMORY;desc.dwWidth=width;desc.dwHeight=height;
        if(SUCCEEDED(hr))hr=dd->CreateSurface(&desc,&back,nullptr);
        PALETTEENTRY colors[256]={};colors[2]={200,80,0,0};colors[3]={0,0,200,0};colors[4]={0,200,0,0};
        if(SUCCEEDED(hr))hr=dd->CreatePalette(DDPCAPS_8BIT|DDPCAPS_ALLOW256,colors,&palette,nullptr);
        if(SUCCEEDED(hr))hr=primary->SetPalette(palette);
        if(SUCCEEDED(hr))hr=back->SetPalette(palette);
        bool mapped=false,unchanged=false,ledger=false;
        std::vector<BYTE> scene(width*height,3);scene[30*width+2]=2;
        Unit unit;unit.width=unit.height=16;
        for(unsigned i=0;i<256;++i){BYTE* rgb=reinterpret_cast<BYTE*>(&unit.palette[i]);rgb[0]=colors[i].peRed;rgb[1]=colors[i].peGreen;rgb[2]=colors[i].peBlue;}
        Triangle triangle={};triangle.texture=-1;triangle.index=2;triangle.vertices[0]={2,0,-2,0,0,15};triangle.vertices[1]={14,0,-2,0,0,15};triangle.vertices[2]={2,0,-14,0,0,15};unit.triangles.push_back(triangle);
        auto mesh=std::make_shared<GpuModels::Mesh>();mesh->skeleton.joints.resize(1);mesh->atlasWidth=mesh->atlasHeight=1;mesh->atlas={2};
        for(const auto& point:triangle.vertices){GpuModels::Vertex vertex;vertex.position={point.x,point.y,point.z};vertex.index=2;mesh->vertices.push_back(vertex);}
        auto skeleton=std::make_shared<GpuModels::Instance>();skeleton->mesh=mesh;skeleton->current.pieces.resize(1);unit.skinned=skeleton;unit.stockSurfaces=false;
        if(SUCCEEDED(hr))
        {
            desc={};desc.dwSize=sizeof(desc);hr=back->Lock(nullptr,&desc,DDLOCK_WAIT,nullptr);
            if(SUCCEEDED(hr))
            {
                MEMORY_BASIC_INFORMATION memory={};VirtualQuery(desc.lpSurface,&memory,sizeof(memory));mapped=memory.Type==MEM_MAPPED;
                g_selected=scene.data();FrameComposing(scene.data(),width,height,width);Publish(Unit(unit));BeginSubject(scene.data());
                RECT clip={0,0,width-1,height-1};ObserveBlit(scene.data(),width,height,width,clip,10,10,16,16,0x004597B0,true);EndSubject();
                for(int y=10;y<26;++y)memset(scene.data()+y*width+10,2,16);
                bool accepted=WantsUnit("CORLEVLR",back);BeginSubject(back);
                Unit secondUnit=unit;secondUnit.triangles[0].index=4;
                secondUnit.palette[2]=secondUnit.palette[4];
                if(!accepted || !Publish(std::move(secondUnit)))hr=E_FAIL;
                ObserveBlit(scene.data(),width,height,width,clip,40,10,16,16,0x004597B0,true);EndSubject();
                for(int y=10;y<26;++y)memset(scene.data()+y*width+40,4,16);
                FrameLocked(desc.lpSurface,width,height,desc.lPitch);ObserveFrameCopy(desc.lpSurface,width,height,desc.lPitch,scene.data(),width,height,width,0,0);
                for(int y=0;y<height;++y)memcpy(static_cast<BYTE*>(desc.lpSurface)+y*desc.lPitch,scene.data()+y*width,width);
                FrameCopied();back->Unlock(nullptr);
                NativeOverlaySurface overlay(back);RECT rect={12,22,13,23};DDBLTFX fill={};fill.dwSize=sizeof(fill);fill.dwFillColor=4;
                bool opaque=overlay.OpaqueForTest(&rect,nullptr,nullptr,DDBLT_COLORFILL|DDBLT_WAIT);
                bool copied=g_tracking.copied;g_tracking.copied=false;bool phaseGuard=!overlay.OpaqueForTest(&rect,nullptr,nullptr,DDBLT_COLORFILL|DDBLT_WAIT);g_tracking.copied=copied;
                bool complete=g_tracking.copyFinished;g_tracking.copyFinished=false;phaseGuard=!overlay.OpaqueForTest(&rect,nullptr,nullptr,DDBLT_COLORFILL|DDBLT_WAIT) && phaseGuard;g_tracking.copyFinished=complete;opaque=opaque && phaseGuard;
                LPDIRECTDRAWSURFACE spare=nullptr;DDSURFACEDESC scratch={};scratch.dwSize=sizeof(scratch);scratch.dwFlags=DDSD_CAPS|DDSD_WIDTH|DDSD_HEIGHT;scratch.ddsCaps.dwCaps=DDSCAPS_OFFSCREENPLAIN|DDSCAPS_SYSTEMMEMORY;scratch.dwWidth=scratch.dwHeight=16;
                bool copyReady=SUCCEEDED(dd->CreateSurface(&scratch,&spare,nullptr));RECT sourceRect={0,0,1,1};
                struct Clipped final:NativeOverlaySurface{explicit Clipped(LPDIRECTDRAWSURFACE p):NativeOverlaySurface(p){}HRESULT __stdcall GetClipper(LPDIRECTDRAWCLIPPER* p) override{*p=nullptr;return DD_OK;}} clipped(back);
                struct Alias final:NativeOverlaySurface{explicit Alias(LPDIRECTDRAWSURFACE p):NativeOverlaySurface(p){}HRESULT __stdcall GetSurfaceDesc(LPDDSURFACEDESC p) override{HRESULT r=NativeOverlaySurface::GetSurfaceDesc(p);if(SUCCEEDED(r))p->lpSurface=static_cast<BYTE*>(p->lpSurface)+1;return r;}} alias(back);
                NativeOverlaySurface withClipper(&clipped);RECT invalid={-1,0,1,1};
                bool guards=!withClipper.OpaqueForTest(&rect,nullptr,nullptr,DDBLT_COLORFILL|DDBLT_WAIT) && !overlay.OpaqueForTest(&rect,&alias,&sourceRect,DDBLT_WAIT) && !overlay.OpaqueForTest(&invalid,nullptr,nullptr,DDBLT_COLORFILL|DDBLT_WAIT) && !overlay.OpaqueForTest(&rect,spare,&sourceRect,DDBLT_WAIT|DDBLT_ROP);
                DDSURFACEDESC unsafe={};unsafe.dwSize=sizeof(unsafe);back->GetSurfaceDesc(&unsafe);unsafe.ddpfPixelFormat.dwRGBBitCount=16;guards=!NativeOverlaySurface::SurfaceBytesForTest(unsafe) && guards;unsafe.ddpfPixelFormat.dwRGBBitCount=8;unsafe.lpSurface=reinterpret_cast<void*>(~uintptr_t(0)-2);guards=!NativeOverlaySurface::SurfaceBytesForTest(unsafe) && guards;
                opaque=guards && opaque;
                if(copyReady)
                {
                    opaque=overlay.OpaqueForTest(&rect,spare,&sourceRect,DDBLT_WAIT) && !overlay.OpaqueForTest(&rect,spare,&sourceRect,DDBLT_WAIT|DDBLT_KEYSRC) && !overlay.OpaqueForTest(&rect,back,&sourceRect,DDBLT_WAIT) && opaque;
                    spare->Blt(nullptr,nullptr,nullptr,DDBLT_COLORFILL|DDBLT_WAIT,&fill);
                }
                struct Fail final:NativeOverlaySurface{explicit Fail(LPDIRECTDRAWSURFACE p):NativeOverlaySurface(p){}HRESULT __stdcall Blt(LPRECT,LPDIRECTDRAWSURFACE,LPRECT,DWORD,LPDDBLTFX) override{return E_FAIL;}} failed(back);
                NativeOverlaySurface attempt(&failed);RECT failedRect={13,22,14,23};auto beforeFailure=g_layers[0].mask;
                opaque=attempt.Blt(&failedRect,nullptr,nullptr,DDBLT_COLORFILL|DDBLT_WAIT,&fill)==E_FAIL && g_layers[0].mask==beforeFailure && opaque;
                hr=overlay.Blt(&rect,nullptr,nullptr,DDBLT_COLORFILL|DDBLT_WAIT,&fill);scene[22*width+12]=4;
                if(copyReady){opaque=SUCCEEDED(overlay.Blt(&rect,spare,&sourceRect,DDBLT_WAIT,nullptr)) && opaque;opaque=SUCCEEDED(overlay.BltFast(rect.left,rect.top,spare,&sourceRect,DDBLTFAST_WAIT)) && opaque;spare->Release();}
                printf("Opaque backend R44: independentFillCopyAndFastCopyQualifiedKeyedAliasRefusedFailedCopyPreservesOwnership=%u sourceCreated=%u clipperPartialAliasBadRectRopFormatOverflowAndCopiedTargetGuards=1\n",opaque,copyReady);if(!opaque || !copyReady)hr=E_FAIL;
                // Whiteboard display-line regression check (R108): diagonal line over a hardware model
                // captures as a native GPU line without punching a bounding-box hole in the model mask,
                // gets masked by later display overwrites, and restores to display only on recovery.
                {
                    const auto savedModelMask=g_layers[0].mask;
                    const size_t layersBefore=g_layers.size();
                    const RECT clip={0,0,width,height};
                    bool wbLine=CaptureDisplayLine(g_tracking.display,g_tracking.displayPitch,clip,11,21,15,25,6,false);
                    wbLine=wbLine && g_layers.size()==layersBefore+1 && g_layers[0].mask==savedModelMask;
                    if(wbLine)
                    {
                        const auto& added=g_layers.back();
                        wbLine=added.lineColor==6 && added.displayOnly && added.lineX0==11 && added.lineY0==21 && added.lineX1==15 && added.lineY1==25;
                        RECT over={13,23,14,24};
                        ObserveDisplayOverwrite(over);
                        wbLine=wbLine && added.mask[(23-added.rect.top)*added.unit->width+(13-added.rect.left)]==0 &&
                            added.mask[(21-added.rect.top)*added.unit->width+(11-added.rect.left)]==255;
                        // Pop the synthetic test line and restore model mask so the rest of the smoke check is untouched.
                        g_layers.pop_back();g_layerVisits.pop_back();
                        g_layers[0].mask=savedModelMask;
                        for(auto& cell:g_layerGrid)while(!cell.empty() && cell.back()>=layersBefore)cell.pop_back();
                        g_ownershipLayers=g_layers.size();
                    }
                    // Also verify ObserveLineWrite fallback erases only diagonal pixels, never off-diagonal corners.
                    ObserveLineWrite(g_tracking.display,g_tracking.displayPitch,11,21,15,25);
                    wbLine=wbLine &&
                        g_layers[0].mask[(21-g_layers[0].rect.top)*g_layers[0].unit->width+(11-g_layers[0].rect.left)]==0 &&
                        g_layers[0].mask[(25-g_layers[0].rect.top)*g_layers[0].unit->width+(15-g_layers[0].rect.left)]==0 &&
                        g_layers[0].mask[(21-g_layers[0].rect.top)*g_layers[0].unit->width+(15-g_layers[0].rect.left)]==255 &&
                        g_layers[0].mask[(25-g_layers[0].rect.top)*g_layers[0].unit->width+(11-g_layers[0].rect.left)]==255;
                    g_layers[0].mask=savedModelMask;
                    printf("Whiteboard display lines R108: nativeLinePreservesModelMaskAndFallbackErasesDiagonalOnly=%u\n",wbLine);
                    if(!wbLine)hr=E_FAIL;
                }
                desc={};desc.dwSize=sizeof(desc);if(SUCCEEDED(hr))hr=back->Lock(nullptr,&desc,DDLOCK_READONLY|DDLOCK_WAIT,nullptr);
                if(SUCCEEDED(hr))
                {
                    CaptureFinalFrame(desc.lpSurface,width,height,desc.lPitch);
                    unchanged=true;for(int y=0;y<height;++y)unchanged=unchanged && !memcmp(static_cast<BYTE*>(desc.lpSurface)+y*desc.lPitch,scene.data()+y*width,width);
                    back->Unlock(nullptr);FramePresented();
                    ledger=g_worldFrame && g_worldFrame->mask[12*16+2]==0 && g_worldFrame->mask[12*16+3]==255;
                    hr=primary->Blt(nullptr,back,nullptr,DDBLT_WAIT,nullptr);
                    DWORD start=GetTickCount();while(GetTickCount()-start<3000 && !InterlockedCompareExchange(&g_backendTestResult,0,0))
                    {AcquireSRWLockExclusive(&g_mailboxLock);g_worldAt=GetTickCount();ReleaseSRWLockExclusive(&g_mailboxLock);primary->Blt(nullptr,back,nullptr,DDBLT_WAIT,nullptr);MSG msg;while(PeekMessageA(&msg,nullptr,0,0,PM_REMOVE)){TranslateMessage(&msg);DispatchMessageA(&msg);}Sleep(10);}
                }
            }
        }
        LONG output=InterlockedCompareExchange(&g_backendTestResult,0,0);
        bool cursorStable=false;
        if(SUCCEEDED(hr) && output==1)
        {
            auto before=g_worldFrame;
            ExternalDisplayWrite();InterlockedExchange(&g_backendTestResult,0);
            DWORD started=GetTickCount();
            while(GetTickCount()-started<1000 && !InterlockedCompareExchange(&g_backendTestResult,0,0))
            {
                AcquireSRWLockExclusive(&g_mailboxLock);g_worldAt=GetTickCount();ReleaseSRWLockExclusive(&g_mailboxLock);
                primary->Blt(nullptr,back,nullptr,DDBLT_WAIT,nullptr);
                MSG msg;while(PeekMessageA(&msg,nullptr,0,0,PM_REMOVE)){TranslateMessage(&msg);DispatchMessageA(&msg);}Sleep(10);
            }
            cursorStable=g_worldFrame==before && InterlockedCompareExchange(&g_backendTestResult,0,0)==1 &&
                InterlockedCompareExchange(&g_testStableStatus,0,0)==1;
        }
        if(SUCCEEDED(hr) && output==1)
        {
            desc={};desc.dwSize=sizeof(desc);HRESULT locked=back->Lock(nullptr,&desc,DDLOCK_WAIT,nullptr);
            if(SUCCEEDED(locked))
            {
                std::vector<BYTE> owned(scene.size());std::vector<double> baseCosts,extraCosts;
                LARGE_INTEGER frequency;QueryPerformanceFrequency(&frequency);
                for(unsigned sample=0;sample<120;++sample)
                {
                    LARGE_INTEGER begin,middle,end;QueryPerformanceCounter(&begin);
                    for(int y=0;y<height;++y)memcpy(static_cast<BYTE*>(desc.lpSurface)+y*desc.lPitch,scene.data()+y*width,width);
                    QueryPerformanceCounter(&middle);
                    RECT all={0,0,width,height};CopyRows(owned.data(),static_cast<BYTE*>(desc.lpSurface),desc.lPitch,all);
                    QueryPerformanceCounter(&end);
                    if(sample>=20){baseCosts.push_back((middle.QuadPart-begin.QuadPart)*1000.0/frequency.QuadPart);extraCosts.push_back((end.QuadPart-middle.QuadPart)*1000.0/frequency.QuadPart);}
                }
                std::sort(baseCosts.begin(),baseCosts.end());std::sort(extraCosts.begin(),extraCosts.end());
                printf("Actual bitmap CPU copy cost: size=%dx%d samples=%u baselineCopyMedianMs=%.3f baselineP95Ms=%.3f additionalOwnedSnapshotMedianMs=%.3f additionalP95Ms=%.3f gameFPS=unmeasured\n",width,height,static_cast<unsigned>(baseCosts.size()),baseCosts[50],baseCosts[95],extraCosts[50],extraCosts[95]);
                unchanged=unchanged && owned==scene;back->Unlock(nullptr);
            }
            else hr=locked;
        }
        printf("Actual backend: HRESULT=%08lX mappedBitmap=%u commandOverlay=%u originalPixelsUnchanged=%u backendThreadNativeRGBAAndAA=%ld swaps=%u publishedFrameAfterCursorWriteAndStableHUD=%u nativeLayers=%u\n",hr,mapped,ledger,unchanged,output,g_swaps,cursorStable,g_worldFrame ? static_cast<unsigned>(g_worldFrame->layers.size()) : 0);
        InterlockedExchange(&g_backendTest,0);
        if(SUCCEEDED(hr) && output==1)
        {
            auto frozen=g_worldFrame;std::vector<double> stockTimes,nativeTimes;
            InterlockedExchange(&g_benchmark,1);LARGE_INTEGER frequency;QueryPerformanceFrequency(&frequency);
            bool timed=true;
            for(unsigned mode=0;mode<2 && timed;++mode)
            {
                TDrawDisplayStatistics priorStats={sizeof(priorStats),TDRAW_OWNED_DISPLAY_ABI};
                if(getDisplayStats)getDisplayStats(&priorStats);
                SceneHardware(mode!=0);
                for(unsigned sample=0;sample<80;++sample)
                {
                    LARGE_INTEGER begin,end;QueryPerformanceCounter(&begin);
                    if(sample%5==0)ExternalDisplayWrite();
                    if(mode)
                    {
                        // Fresh owned frame each submission forces the same upload
                        // work as live frames; static geometry remains cached.
                        auto next=AcquireFrameSlot();
                        if(!next){timed=false;break;}
                        next->width=frozen->width;next->height=frozen->height;next->rect=frozen->rect;next->unit=frozen->unit;
                        next->serial=frozen->serial;next->displayEpoch=frozen->displayEpoch;
                        next->background=frozen->background;next->mask=frozen->mask;next->backgroundPrepared=frozen->backgroundPrepared;next->layers=frozen->layers;next->identity=frozen->identity;next->subjects=frozen->subjects;next->indices=frozen->indices;next->frame=++g_frameSequence;
                        AcquireSRWLockExclusive(&g_mailboxLock);g_worldFrame=std::move(next);g_worldAt=GetTickCount();ReleaseSRWLockExclusive(&g_mailboxLock);
                    }
                    LONG before=InterlockedCompareExchange(&g_testSwapSequence,0,0);
                    hr=primary->Blt(nullptr,back,nullptr,DDBLT_WAIT,nullptr);
                    DWORD started=GetTickCount();
                    while(InterlockedCompareExchange(&g_testSwapSequence,0,0)==before && GetTickCount()-started<1000)
                    {MSG msg;while(PeekMessageA(&msg,nullptr,0,0,PM_REMOVE)){TranslateMessage(&msg);DispatchMessageA(&msg);}Sleep(0);}
                    QueryPerformanceCounter(&end);
                    if(FAILED(hr) || InterlockedCompareExchange(&g_testSwapSequence,0,0)==before){timed=false;break;}
                    if(sample>=20)(mode ? nativeTimes : stockTimes).push_back((end.QuadPart-begin.QuadPart)*1000.0/frequency.QuadPart);
                }
                if(getDisplayStats)
                {
                    TDrawDisplayStatistics after={sizeof(after),TDRAW_OWNED_DISPLAY_ABI};getDisplayStats(&after);
                    printf("Owned backend phase: mode=%s earlyFrames=%lu lateFrames=%lu retained=%lu upstreamSurfaceUploads=%lu upstreamPaletteUploads=%lu upstreamStockDraws=%lu swaps=%lu syntheticOnly=1\n",mode?"native":"stock",after.earlyRendered-priorStats.earlyRendered,after.lateRendered-priorStats.lateRendered,after.retained-priorStats.retained,after.surfaceUploads-priorStats.surfaceUploads,after.paletteUploads-priorStats.paletteUploads,after.stockDraws-priorStats.stockDraws,after.swaps-priorStats.swaps);
                }
            }
            InterlockedExchange(&g_benchmark,0);
            if(timed)
            {
                std::sort(stockTimes.begin(),stockTimes.end());std::sort(nativeTimes.begin(),nativeTimes.end());
                printf("Matched actual backend: gpuBones=1 staticTriangles=2 size=%dx%d samplesPerMode=60 stockSubmitToSwapMedianMs=%.3f stockP95Ms=%.3f nativeFreshFrameToSwapMedianMs=%.3f nativeP95Ms=%.3f nativeLastAsyncGpuMs=%.3f gameFPS=unmeasured\n",width,height,stockTimes[30],stockTimes[57],nativeTimes[30],nativeTimes[57],g_renderer.gpuNs/1000000.0);
            }
            else {printf("Matched actual backend: timed out\n");hr=E_FAIL;}
        }
        bool replacementBackend=false;
        if(SUCCEEDED(hr) && output==1)
        {
            auto replacement=std::make_shared<WorldFrame>(*g_worldFrame);
            for(auto& layer:replacement->layers)layer.cpuSkipped=true;
            desc={};desc.dwSize=sizeof(desc);hr=back->Lock(nullptr,&desc,DDLOCK_WAIT,nullptr);
            if(SUCCEEDED(hr))
            {
                for(int y=0;y<height;++y)memcpy(static_cast<BYTE*>(desc.lpSurface)+y*desc.lPitch,replacement->indices.data()+y*width,width);
                replacementBackend=static_cast<const BYTE*>(desc.lpSurface)[14*desc.lPitch+14]==3;back->Unlock(nullptr);
                replacement->frame=++g_frameSequence;
                AcquireSRWLockExclusive(&g_mailboxLock);g_worldFrame=replacement;g_worldAt=GetTickCount();ReleaseSRWLockExclusive(&g_mailboxLock);
                InterlockedExchange(&g_displayOmitted,1);InterlockedExchange(&g_backendTest,1);InterlockedExchange(&g_backendTestResult,0);
                DWORD began=GetTickCount();
                while(GetTickCount()-began<1000 && !InterlockedCompareExchange(&g_backendTestResult,0,0))
                {primary->Blt(nullptr,back,nullptr,DDBLT_WAIT,nullptr);MSG msg;while(PeekMessageA(&msg,nullptr,0,0,PM_REMOVE)){TranslateMessage(&msg);DispatchMessageA(&msg);}Sleep(1);}
                replacementBackend=replacementBackend && InterlockedCompareExchange(&g_backendTestResult,0,0)==1 && ReplacedCount()==2;
                desc={};desc.dwSize=sizeof(desc);hr=back->Lock(nullptr,&desc,DDLOCK_WAIT,nullptr);
                if(SUCCEEDED(hr)){replacementBackend=replacementBackend && static_cast<const BYTE*>(desc.lpSurface)[14*desc.lPitch+14]==3;back->Unlock(nullptr);}else replacementBackend=false;
                InterlockedExchange(&g_backendTest,0);InterlockedExchange(&g_displayOmitted,0);
            }
        }
        printf("Actual backend replacement: cpuBaseModelPixelsAbsentAndUnmodifiedNativeRGBAAndStockOverlayVisible=%u presentedCpuSkipGroups=%u syntheticOnly=1\n",replacementBackend,ReplacedCount());
        bool settingsReset=true;
        bool providerTest=!g_testOpenGLModule;
        if(getSettings && requestSettings && initializeSettings && replacementBackend)
        {
            TDrawDisplaySettings original={sizeof(original),TDRAW_DISPLAY_SETTINGS_ABI};settingsReset=getSettings(&original,nullptr)!=FALSE;
            for(unsigned pass=0;pass<3 && settingsReset;++pass)
            {
                TDrawDisplaySettings next=original;next.maxfps=pass?original.maxfps:144;next.vsync=FALSE;
                next.shaderPath[0]=0;
                if(pass==0)
                    next.shaderMode=TDRAW_SHADER_JINC2_DEDITHER;
                else if(pass==1)
                    next.shaderMode=TDRAW_SHADER_NEAREST;
                else
                    next.shaderMode=TDRAW_SHADER_CATMULL_ROM;
                settingsReset=requestSettings(&next)!=FALSE;
                InterlockedExchange(&g_displayOmitted,1);InterlockedExchange(&g_backendTest,0);InterlockedExchange(&g_backendTestResult,0);
                bool armedAfterApply=false;
                TDrawDisplaySettingsStatus status={sizeof(status),TDRAW_DISPLAY_SETTINGS_ABI};DWORD began=GetTickCount();
                while(settingsReset && GetTickCount()-began<3000)
                {
                    MSG msg;while(PeekMessageA(&msg,nullptr,0,0,PM_REMOVE)){TranslateMessage(&msg);DispatchMessageA(&msg);}
                    TDrawDisplaySettings current={sizeof(current),TDRAW_DISPLAY_SETTINGS_ABI};settingsReset=getSettings(&current,&status) && settingsReset;
                    if(!armedAfterApply && !status.pending && status.applied>=pass+1)
                    {
                        // The prior thread has joined before applied increments.
                        // Only accept pixel evidence from the replacement context.
                        InterlockedExchange(&g_backendTestResult,0);
                        InterlockedExchange(&g_backendTest,1);
                        armedAfterApply=true;
                    }
                    AcquireSRWLockExclusive(&g_mailboxLock);g_worldAt=GetTickCount();ReleaseSRWLockExclusive(&g_mailboxLock);
                    HRESULT present=primary->Blt(nullptr,back,nullptr,DDBLT_WAIT,nullptr);settingsReset=SUCCEEDED(present) && settingsReset;
                    if(armedAfterApply && InterlockedCompareExchange(&g_backendTestResult,0,0)==1)break;
                    Sleep(1);
                }
                settingsReset=settingsReset && !status.pending && !status.lastError && status.applied>=pass+1 &&
                    InterlockedCompareExchange(&g_backendTestResult,0,0)==1 &&
                    GetPrivateProfileIntA("TDrawDisplay","ShaderMode",-1,ini)==next.shaderMode;
                InterlockedExchange(&g_backendTest,0);InterlockedExchange(&g_displayOmitted,0);
            }
            if(settingsReset && g_testOpenGLModule)
            {
                TDrawDisplaySettings next={sizeof(next),TDRAW_DISPLAY_SETTINGS_ABI};
                TDrawDisplaySettingsStatus status={sizeof(status),TDRAW_DISPLAY_SETTINGS_ABI};
                providerTest=getSettings(&next,&status)!=FALSE;
                int startup=next.graphicsBackend;
                bool fallback=status.backendFallback!=FALSE;
                HMODULE module=g_testOpenGLModule();
                char path[MAX_PATH]={};GetModuleFileNameA(module,path,MAX_PATH);
                bool zink=strstr(path,"\\TDrawVulkan\\")!=nullptr;
                bool legacyFiles=GetFileAttributesA("ddraw.dll")!=INVALID_FILE_ATTRIBUTES ||
                    GetFileAttributesA("ddraw.ini")!=INVALID_FILE_ATTRIBUTES;
                printf("Owned GL: startup=%d zinkModule=%u fallback=%u legacyFiles=%u module=%s\n",
                    startup,zink,fallback,legacyFiles,path);
                next.graphicsBackend=startup==TDRAW_BACKEND_VULKAN?TDRAW_BACKEND_OPENGL:TDRAW_BACKEND_VULKAN;
                providerTest=module && (!fallback || startup==TDRAW_BACKEND_VULKAN) &&
                    zink==(startup==TDRAW_BACKEND_VULKAN && !fallback) &&
                    requestSettings(&next) && providerTest;
                DWORD began=GetTickCount();
                while(providerTest && GetTickCount()-began<1000)
                {
                    MSG msg;while(PeekMessageA(&msg,nullptr,0,0,PM_REMOVE)){TranslateMessage(&msg);DispatchMessageA(&msg);}
                    TDrawDisplaySettings current={sizeof(current),TDRAW_DISPLAY_SETTINGS_ABI};
                    providerTest=getSettings(&current,&status)!=FALSE;
                    if(!status.pending)break;
                    Sleep(1);
                }
                providerTest=providerTest && !status.pending && !status.lastError && status.backendRestartRequired==(next.graphicsBackend!=status.activeBackend) &&
                    g_testOpenGLModule()==module && GetPrivateProfileIntA("TDrawDisplay","GraphicsBackend",-1,ini)==next.graphicsBackend;
                printf("Owned GL: providerSavedForRestartWithoutChangingActiveModule=%u\n",providerTest);
            }
            printf("Owned GLSL picker: nativeRGBAAAAndCorrectVerticalShaderInputAcrossFileOffAndDefaultContextResets=%u noGameLaunched=1\n",settingsReset);
        }
        Shutdown();
        if(back)back->Release();if(primary)primary->Release();if(palette)palette->Release();if(dd)dd->Release();DestroyWindow(window);
        // Backend owns its render thread until the final DirectDraw release.
        return SUCCEEDED(hr) && mapped && ledger && unchanged && output==1 && cursorStable && replacementBackend && settingsReset && providerTest ? 0 : 5;
    }
#endif

}

#endif // HARDWARE_RENDERER_ENABLE
