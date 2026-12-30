#pragma once
#include "config.h"
#include "UnitPose.h"
#include "VisualMotion.h"
#include <Windows.h>
#include <array>
#include <memory>
#include <vector>
#if HARDWARE_RENDERER_ENABLE || defined(TADR_MODEL_TEST)
#include "Vulkan/ModelTileInput.h"
#endif
#ifdef TADR_MODEL_TEST
#include <cstdio>
#endif

namespace GpuModels
{
    // Static per-type vertices stay in REST coordinates. Normal model posing
    // runs on the GPU; rare stock recovery derives separate owned CPU data.
    // Live dont-cache pieces use the stock unshaded pass. Explicit dont-shade
    // also bypasses the lighting LUT; row15 is not assumed to be identity.
    inline bool PieceShaded(BYTE flags){return (flags&6)==6;}
    struct Vertex
    {
        UnitPose::Vec3 position,normal;
        float u=0,v=0,piece=0,index=0;
        float qx=0,qy=0,qa=1,qb=1;
        float rx=0,ry=0,rw=0,rh=0;
        float textured=0;
        std::array<float,3> bary={},boundary={};
    };
    inline uint64_t NextMeshSerial()
    {
        static volatile LONG64 next = 0;
        return static_cast<uint64_t>(InterlockedIncrement64(&next));
    }
    struct Mesh
    {
        struct AnimatedFace
        {
            struct FrameRect { float rx=0,ry=0,rw=0,rh=0; };
            uint16_t pieceIndex=0,faceIndex=0;
            uint32_t templateStart=0,templateCount=0;
            std::vector<FrameRect> frames;
        };
        UnitPose::Skeleton skeleton;
        std::vector<Vertex> vertices;
        std::vector<Vertex> animTemplates;
        std::vector<AnimatedFace> animatedFaces;
        std::vector<float> pieceRadius;
        unsigned atlasWidth=0,atlasHeight=0;
        std::vector<BYTE> atlas;
        uint64_t cacheSerial=NextMeshSerial();
        mutable volatile LONG checked=0; // immutable once published; copies revalidate
        Mesh()=default;
        Mesh(const Mesh& other):skeleton(other.skeleton),vertices(other.vertices),animTemplates(other.animTemplates),animatedFaces(other.animatedFaces),pieceRadius(other.pieceRadius),atlasWidth(other.atlasWidth),atlasHeight(other.atlasHeight),atlas(other.atlas),cacheSerial(NextMeshSerial()){}
        Mesh& operator=(const Mesh& other)
        {if(this!=&other){skeleton=other.skeleton;vertices=other.vertices;animTemplates=other.animTemplates;animatedFaces=other.animatedFaces;pieceRadius=other.pieceRadius;atlasWidth=other.atlasWidth;atlasHeight=other.atlasHeight;atlas=other.atlas;cacheSerial=NextMeshSerial();InterlockedExchange(&checked,0);}return *this;}
    };
    struct Instance
    {
        std::shared_ptr<const Mesh> mesh;
        std::vector<Vertex> animVertices;
        UnitPose::Sample current;
        std::shared_ptr<const UnitPose::Sample> previous;
        std::shared_ptr<const VisualMotion::Track> motion;
        bool smooth=true,lit=false;
        uint8_t shadow=0; // 0=none, 1=structure slant shadow, 2=mobile silhouette shadow, 3=in-tile attached exit shadow
        UnitPose::Vec3 sun;
        float shadeScale=5,zeroShade=5;
        float depthBias=0; // heightKey-only offset (leaves screen projection & localHeight waterline intact)
        bool constructing=false;
        float nanoThreshold=0,wireIndex=160;
        std::array<float,3> nanoColors={{-1,-1,-1}}; // above, band, below
        float waterCut=-1,digCut=-1;
        int waterMode=0; // 1 erase, 2 original palette remap
        std::vector<BYTE> water;
    };
    void Construction(Instance& instance,float remaining,unsigned slot,uint32_t tick);
    bool Valid(const Instance& instance);
#if HARDWARE_RENDERER_ENABLE
    bool PrepareNativeTile(const Instance& instance, unsigned width,unsigned height,float hotX,float hotY,
        BYTE key,float bias,unsigned scale,unsigned scaleY,UnitPose::Vec3 origin,int64_t now,int64_t frequency,
        TDrawVulkan::ModelTileParams& params,UnitPose::Result& pose,std::vector<float>& flags,std::array<float,4>& bounds,
        const UnitPose::Result* reusedPose = nullptr);
#endif
    UnitPose::Vec3 ViewOffset(const Instance& instance);
    // For an attached child (depth > 0) with its own independent VisualMotion::Track
    // (distinct from the parent's), return the hotspot delta needed to place the child
    // at its own smoothly interpolated screen position inside the parent's tile.
    inline UnitPose::Vec3 ChildMotionDelta(const Instance* rootInst,const Instance& childInst,UnitPose::Vec3 origin,int64_t now,int64_t frequency,bool localTile)
    {
        if(!childInst.motion || !rootInst || !rootInst->motion || childInst.motion.get()==rootInst->motion.get())return {};
        const auto& ct=*childInst.motion;
        const auto& rt=*rootInst->motion;
        const bool isShadow=(childInst.shadow!=0);
        float childScreenX=static_cast<float>(ct.anchorX+(isShadow?5:0));
        float childScreenY=static_cast<float>(isShadow?ct.shadowAnchorY:ct.anchorY);
        float rootScreenX=static_cast<float>(rt.anchorX);
        float rootScreenY=static_cast<float>(rt.anchorY);
        if(localTile)
        {
            const auto cm=VisualMotion::Offset(ct,now,frequency,isShadow);
            const auto rm=VisualMotion::Offset(rt,now,frequency,false);
            childScreenX+=cm.x;childScreenY+=cm.y;
            rootScreenX+=rm.x;rootScreenY+=rm.y;
        }
        const float tileProjX=origin.x;
        const float tileProjY=-origin.z-0.5f*origin.y;
        return {(childScreenX-rootScreenX)-tileProjX,(childScreenY-rootScreenY)-tileProjY,0.f};
    }
    // Travel belongs to composition: keep the local texel/raster phase fixed.
    void LocalTiles(bool enabled);
    bool LocalTiles();
    bool RenderStamp(const Instance& instance,std::vector<BYTE>& bytes);
    // Existing context/FBO, already cleared by the caller. No context switch or
    // CPU pixel return. The caller's framebuffer contains true-colour model pixels.
    bool Draw(const Instance& instance,unsigned width,unsigned height,float hotX,float hotY,
              BYTE key,float heightBias,const DWORD* palette,const std::vector<BYTE>& shade,UnitPose::Vec3 origin={},float rasterScale=4,float rasterScaleY=0,bool attached=false);
    struct RecoveryGeometry;
    std::shared_ptr<RecoveryGeometry> CreateRecoveryGeometry(uintptr_t identity=0,size_t* remaining=nullptr);
    struct RecoveryCacheProfile {uint64_t hits=0,builds=0,replacements=0;size_t entries=0,bytes=0;};
    RecoveryCacheProfile RecoveryCacheStatistics();
    void ClearRecoveryCache();
    void BeginRecoveryFrame();
    // Render-thread only, outside a batch. Delete only with verified current namespace.
    void ResetContext(bool releaseCurrent);
    bool SpatialRecoveryReady(const RecoveryGeometry* geometry);
    // Rare effect recovery only: owned data, no GL/engine/scratch-buffer calls.
    bool RecoverEffect(const Instance& instance,unsigned width,unsigned height,int hotX,int hotY,BYTE key,std::vector<BYTE>& pixels,const RECT* region=nullptr,RecoveryGeometry* prepared=nullptr,size_t* remaining=nullptr,float bias=50.f);
    // Rare fallback uses owned geometry/materials only. Shared depth preserves
    // attached groups without re-entering TA or modifying its sprite arena.
    bool RecoverIndexed(const Instance& instance,unsigned width,unsigned height,int hotX,int hotY,BYTE key,float heightBias,
        const std::vector<BYTE>& shade,std::vector<BYTE>& pixels,std::vector<float>& depth,const RECT& clip,UnitPose::Vec3 origin={},RecoveryGeometry* prepared=nullptr,size_t* remaining=nullptr,bool attached=false);
    struct InstanceDraw
    {
        const Instance* instance=nullptr;unsigned width=0,height=0;int hotX=0,hotY=0;
        unsigned x=0,y=0,scale=1,scaleY=1;BYTE key=1;float heightBias=50;const DWORD* palette=nullptr;const std::vector<BYTE>* shade=nullptr;
    };
    bool DrawInstances(const std::vector<InstanceDraw>& draws,unsigned pageWidth,unsigned pageHeight);
    // Distinct one-bone effects share a bounded streaming draw, never a forced rest mesh.
    bool DrawEffects(const std::vector<InstanceDraw>& draws,unsigned pageWidth,unsigned pageHeight);
    void EffectStatistics(unsigned& draws,unsigned& models);
    void InstanceStatistics(unsigned& draws,unsigned& instances);
    bool ProjectedBounds(const Instance& instance,int hotX,int hotY,UnitPose::Vec3 origin,float& left,float& top,float& right,float& bottom);
    unsigned GeometryUploads();
    bool BeginBatch();
    void EndBatch();
    void FinishBatchDraw();
#ifdef TADR_MODEL_TEST
    bool ExportTileInputs(FILE* file,const Instance& instance,unsigned width,unsigned height,int hotX,int hotY,
        BYTE key,float bias,const DWORD* palette,const std::vector<BYTE>& shade,unsigned scale,unsigned scaleY,UnitPose::Vec3 origin={});
    void AllowBatch(bool enabled);
    bool RecoveryEpochChecks();
    void AllowRecovery46(bool enabled,bool persistent=false);
    bool Recovery46Checks();
    void AllowInstancing(bool enabled);
    void AllowEffectBatching(bool enabled);
    void AllowCaptureOptimisations(bool enabled);
    bool BoundsCacheChecks();
    void AllowRecoveryOptimisations(bool enabled);
    void AllowRecoveryCells(bool enabled);
    bool RecoveryCellChecks();
    bool RecoveryPoolChecks();
    void AllowRecoveryFloors(bool enabled);
    bool RecoveryFloorChecks();
#endif
    int SmokeTest();
}
