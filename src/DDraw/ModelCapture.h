#pragma once
#include "HardwareFrameBridge.h"
#include <cstdint>
namespace ModelCapture
{
    struct CaptureProfile
    {
        uint64_t requests=0,hits=0,misses=0,comparisons=0,evictions=0,rescues=0,weakBytes=0;
        uint64_t stampTicks=0,lookupTicks=0,buildTicks=0;
        uint64_t normalFaces=0,uncachedNormalFacesSkipped=0,shadeTableBytes=0;
        uint64_t sharedEffectRequests=0,sharedEffectHits=0,sharedEffectBytes=0,stableEffectRequests=0,stableEffectHits=0;
        uint64_t entries=0,bytes=0,workspaceBytes=0,unitBytes=0,effectBytes=0;
    };
    CaptureProfile Profile();
    void BeginFrame();
    // Only the game-thread commit hook may call Capture. Engine allocations
    // remain owned by that synchronous draw; the returned packet owns its bytes.
    bool Capture(const unsigned char* object,unsigned width,unsigned height,int hotX,int hotY,
                 unsigned char key,bool hasHeight,HardwareFrameBridge::Unit& output);
    // Single-node 46BAE0 / 4211D0 effect/weapon/debris path: no unit owner, COB or child traversal.
    // Set useTeamColor=true only for callers with a team-logo branch (0x4211D0 flying debris).
    bool CaptureEffect(const void* node,const std::array<WORD,3>& angles,HardwareFrameBridge::Unit& output,
        const std::shared_ptr<const VisualMotion::Track>& motion={},BYTE playerColor=0,
        const std::shared_ptr<const UnitPose::Sample>& previousPose={},
        uint32_t currentTick=0,int64_t currentTickStart=0,uint64_t poseIdentity=0,
        bool useTeamColor=false);
    void GameState(bool active);
    void ForgetPoseHistory(const void* object);
    void ObserveTick();
    bool WorldPalette(DWORD* palette);
    void ZeroShade(unsigned level);
    std::shared_ptr<const std::vector<BYTE>> BlendTable();
    std::shared_ptr<const std::vector<BYTE>> LightTable();
    bool CopyLightRow(unsigned row,std::array<BYTE,256>& output);
    const char* LastRefusal();
    bool ShadowGeometrySafe(const void* object);
    struct PreviewVertex
    {
        UnitPose::Vec3 position;
        float sweepDepth = 0;
        PreviewVertex(float x,float y,float z):position{x,y,z}{}
        PreviewVertex(UnitPose::Vec3 p,float depth):position(p),sweepDepth(depth){}
    };
    std::shared_ptr<const GpuModels::Mesh> PreviewMesh(const std::vector<std::vector<PreviewVertex>>& faces);
    bool Preview(const std::shared_ptr<const GpuModels::Mesh>& mesh,unsigned tick,int fill,BYTE edge,unsigned sweep,BYTE sweepColour,HardwareFrameBridge::Unit& output);
#ifdef TADR_MODEL_TEST
    bool SmokeTest();
#ifdef TADR_MODEL_TEST
    int AuditAssetDirectory(const char* path);
#endif
    uint64_t TableRequestsForTest();
#endif
}
