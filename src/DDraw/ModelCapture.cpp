#include "config.h"
#if HARDWARE_RENDERER_ENABLE
#define NOMINMAX
#include "ModelCapture.h"
#include "ModelOptions.h"
#if HARDWARE_RENDERER_ENABLE && !defined(TADR_MODEL_TEST)
#include "DisplayBackend/OwnedSettings.h"
#endif
#ifndef TADR_MODEL_TEST
#if REPAIR_HEALTH_SYNC_ENABLE
#include "RepairHealthSync.h"
#endif
#if TRANSPORT_ANIMATIONS_ENABLE
#include "TransportAnimations.h"
#endif
#if FACTORY_EXIT_DEPTH_ENABLE
#include "FactoryExitDepth.h"
#endif
#include "TeamColorNanolathe.h"
#include "tamem.h"
#include "tafunctions.h"
#else
#include "../../tools/model-test-host.h"
#endif
#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <mutex>
#include <list>
#include <tuple>
#include <unordered_map>
#include <set>

namespace
{
#pragma pack(push,1)
    struct Node { int unused,vertexCount,faceCount,selection;int offset[3];const char* name;const void* gaf;const int* vertices;const void* faces;const Node* sibling;const Node* child;int tail[3]; };
    struct Face { DWORD color;int count;DWORD name;const WORD* indices;DWORD stateA,stateB;const BYTE* sequence;DWORD flags; };
    struct Image { WORD width,height;SHORT hotX,hotY;BYTE key,compressed;WORD children;DWORD reserved;const BYTE* pixels;const BYTE* depth; };
#pragma pack(pop)
    static_assert(sizeof(Node)==64 && sizeof(Face)==32 && sizeof(Image)==24,"retail Win32 layouts");
#ifndef TADR_MODEL_TEST
    static_assert(sizeof(Node)==sizeof(Model3DONode) && offsetof(Node,offset)==offsetof(Model3DONode,OffsetX) &&
        offsetof(Node,sibling)==offsetof(Model3DONode,pSibling) && offsetof(Node,child)==offsetof(Model3DONode,pChild),
        "Node layout must match tamem.h Model3DONode");
    static_assert(sizeof(Face)==sizeof(Model3DOFace) && offsetof(Face,indices)==offsetof(Model3DOFace,pVertexIndices) &&
        offsetof(Face,flags)==offsetof(Model3DOFace,flags),
        "Face layout must match tamem.h Model3DOFace");
#endif
    bool Copy(const void* source,void* out,size_t bytes)
    {__try{if(!source)return false;memcpy(out,source,bytes);return true;}__except(EXCEPTION_EXECUTE_HANDLER){return false;}}
    bool LiveBytesEqual(const BYTE* source,const BYTE* owned,size_t size)
    {
        __try{return source && memcmp(source,owned,size)==0;}
        __except(EXCEPTION_EXECUTE_HANDLER){return false;}
    }
    template<class T>bool Read(const void* base,size_t offset,T& out)
    {
#ifdef TADR_MODEL_TEST
        base=ModelTestHost::Address(base);
#endif
        return base && Copy(static_cast<const BYTE*>(base)+offset,&out,sizeof(out));
    }
    UnitPose::Vec3 Cross(UnitPose::Vec3 a,UnitPose::Vec3 b){return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
    UnitPose::Vec3 Sub(UnitPose::Vec3 a,UnitPose::Vec3 b){return {a.x-b.x,a.y-b.y,a.z-b.z};}
    float Dot(UnitPose::Vec3 a,UnitPose::Vec3 b){return a.x*b.x+a.y*b.y+a.z*b.z;}
    // A cached asset contains values, never source pointers to probe later.
    // Its stamp is rebuilt by following ONLY the current unit's live graph.
    struct Asset {std::shared_ptr<const GpuModels::Mesh> mesh;std::vector<BYTE> stamp;uintptr_t root=0;BYTE color=0;bool effect=false;uint64_t poseIdentity=0,seen=0;};
    // finished: the last capture's raw UnitStruct::Nanoframe was 0. A built unit never becomes a
    // nanoframe again, so finished followed by Nanoframe>0 is a new unit in a recycled slot and
    // Object3do block, and must not interpolate from the dead unit's pose.
    struct History {UnitPose::Sample current;std::shared_ptr<const UnitPose::Sample> previous;bool finished=false;};
    std::unordered_map<const void*,History> history;
    uint64_t epoch=1,assetClock=0;bool inGame=false;DWORD gameThread=0;
    uint32_t seenTick=0;int64_t tickStart=0;
#ifndef TADR_MODEL_TEST
    DWORD cachedFramePalette[256]={};
    bool framePaletteValid=false;
    bool frameBlendTableValid=false;
    bool frameShadeTableValid=false;
    const void* frameShadeTableSource=nullptr;
#endif
    unsigned zeroShade=5;const char* refusal="not captured";
    std::recursive_mutex captureMutex;
    std::vector<const BYTE*> capturePath;
    std::shared_ptr<const std::vector<BYTE>> cloakBlend;
    const void* cloakBlendIdentity=nullptr; // compared only; never followed later
    std::shared_ptr<const std::vector<BYTE>> lightTable;const void* lightTableIdentity=nullptr;
    std::shared_ptr<const std::vector<BYTE>> modelShadeTable;
#include "ModelAssetCache.inl"
    std::shared_ptr<const std::vector<BYTE>> SnapshotShadeTable(const BYTE* source)
    {
        if(!source)return {};
#ifndef TADR_MODEL_TEST
        if(frameShadeTableValid && modelShadeTable && source==frameShadeTableSource)
            return modelShadeTable;
#endif
        if(modelShadeTable && LiveBytesEqual(source,modelShadeTable->data(),modelShadeTable->size()))
        {
#ifndef TADR_MODEL_TEST
            frameShadeTableValid=true;
            frameShadeTableSource=source;
#endif
            return modelShadeTable;
        }
        auto owned=std::make_shared<std::vector<BYTE>>(8192);
        if(!Copy(source,owned->data(),owned->size()))return {};
        captureProfile.shadeTableBytes+=owned->size();
        modelShadeTable=owned;
#ifndef TADR_MODEL_TEST
        frameShadeTableValid=true;
        frameShadeTableSource=source;
#endif
        return owned;
    }
    struct SnapshotTimer
    {
        LARGE_INTEGER begin={};unsigned phase;
        SnapshotTimer(unsigned kind,bool active=true):phase(kind){if(active)QueryPerformanceCounter(&begin);}
        ~SnapshotTimer(){if(begin.QuadPart){LARGE_INTEGER end;QueryPerformanceCounter(&end);HardwareFrameBridge::RecordCaptureCost(phase,end.QuadPart-begin.QuadPart);}}
    };
    struct CapturePath {CapturePath(const BYTE* p){capturePath.push_back(p);}~CapturePath(){capturePath.pop_back();}};
#ifdef TADR_MODEL_TEST
    const BYTE*& testRoot=ModelTestHost::State().root;
#endif
    template<class T>bool ReadOwned(const T* address,T& output)
    {
        return Copy(address,&output,sizeof(output));
    }
    template<class T>void Stamp(std::vector<BYTE>& stamp,const T& value)
    {
        const BYTE* bytes=reinterpret_cast<const BYTE*>(&value);stamp.insert(stamp.end(),bytes,bytes+sizeof(value));
    }
    bool BasePiece(const BYTE* object,size_t count,unsigned& index)
    {
#ifndef TADR_MODEL_TEST
        constexpr size_t kBaseOff=offsetof(Object3doStruct,BaseObject);
        constexpr size_t kPiecesOff=sizeof(Object3doStruct);
        constexpr size_t kPieceStride=sizeof(PrimitiveStruct);
#else
        constexpr size_t kBaseOff=0x1E,kPiecesOff=0x22,kPieceStride=0x36;
#endif
        const BYTE* base=nullptr;if(!Read(object,kBaseOff,base))return false;
        uintptr_t start=reinterpret_cast<uintptr_t>(object)+kPiecesOff,address=reinterpret_cast<uintptr_t>(base);
        if(address<start || (address-start)%kPieceStride)return false;
        index=static_cast<unsigned>((address-start)/kPieceStride);return index<count;
    }
    bool TextureFrame(const Face& f,BYTE ownerColor,bool cached,const Image*& image,bool teamMaterial=true)
    {
        image=nullptr;if(!(f.flags&2)){image=reinterpret_cast<const Image*>(f.stateA);return true;}
        WORD count=0;if(!Read(f.sequence,0,count) || !count || count>4096)return false;
        unsigned index=(teamMaterial && (f.flags&4))?ownerColor:(cached?0:static_cast<WORD>(f.stateA));
#ifndef TADR_MODEL_TEST
        constexpr size_t kFramePtrsOff=offsetof(FXGafStruct,FramePointers);
#else
        constexpr size_t kFramePtrsOff=0x28;
#endif
        return Read(f.sequence,kFramePtrsOff+(index%count)*8,image);
    }
    bool CanPackAnimatedSequence(const Face& f,std::vector<const Image*>& outFrames,uint64_t* outHash=nullptr)
    {
        outFrames.clear();
        if(!(f.flags&2))return false;
        WORD count=0;if(!Read(f.sequence,0,count) || count<2 || count>64)return false;
#ifndef TADR_MODEL_TEST
        constexpr size_t kFramePtrsOff=offsetof(FXGafStruct,FramePointers);
#else
        constexpr size_t kFramePtrsOff=0x28;
#endif
        outFrames.resize(count);
        uint64_t h=14695981039346656037ull;
        auto mix=[&](const void* data,size_t bytes)
        {
            const auto* p=static_cast<const BYTE*>(data);
            for(size_t k=0;k<bytes;++k){h^=p[k];h*=1099511628211ull;}
        };
        mix(&count,sizeof(count));
        size_t totalArea=0;
        for(unsigned k=0;k<count;++k)
        {
            const Image* img=nullptr;
            if(!Read(f.sequence,kFramePtrsOff+k*8,img) || !img)return false;
            Image hdr={};
            if(!Copy(img,&hdr,sizeof(hdr)) || !hdr.width || !hdr.height || hdr.width>256 || hdr.height>256 || hdr.compressed || hdr.children || !hdr.pixels)return false;
            totalArea+=static_cast<size_t>(hdr.width)*hdr.height;
            // Cap per-sequence packed area to 1/16 of the 512x8192 atlas shelf so
            // oversized sequences fall back to per-frame packing instead of
            // causing the whole unit to fail atlas packing.
            if(totalArea>512u*512u)return false;
            outFrames[k]=img;
            if(outHash)
            {
                mix(&img,sizeof(img));
                mix(&hdr.width,sizeof(hdr.width));
                mix(&hdr.height,sizeof(hdr.height));
                mix(&hdr.compressed,sizeof(hdr.compressed));
                mix(&hdr.children,sizeof(hdr.children));
                mix(&hdr.pixels,sizeof(hdr.pixels));
            }
        }
        if(outHash)*outHash=h;
        return true;
    }
#pragma pack(push,1)
    struct NodeStamp {const Node* address;int vertexCount,faceCount,selection;int offset[3];const int* vertices;const void* faces;const Node* sibling;const Node* child;};
    struct FaceStamp {BYTE index;int count;const WORD* indices;BYTE flags;};
    struct ImageStamp {WORD width,height;BYTE compressed;WORD children;const BYTE* pixels;};
#pragma pack(pop)
    static_assert(sizeof(NodeStamp)==44 && sizeof(FaceStamp)==10 && sizeof(ImageStamp)==11,"unchanged Win32 stamp bytes");
    bool SnapshotPieces(const BYTE* object,size_t count,CaptureWorkspace& workspace)
    {
#ifndef TADR_MODEL_TEST
        constexpr size_t kPiecesOff=sizeof(Object3doStruct);
        constexpr size_t kPieceStride=sizeof(PrimitiveStruct);
        constexpr size_t kFlagsOff=offsetof(PrimitiveStruct,Flags);
#else
        constexpr size_t kPiecesOff=0x22,kPieceStride=0x36,kFlagsOff=0x28;
#endif
        workspace.pieces.clear();if(!BatchedCapture())return true;
        if(!count || count>256)return false;workspace.pieces.resize((count-1)*kPieceStride+kFlagsOff+1);
        return Copy(object+kPiecesOff,workspace.pieces.data(),workspace.pieces.size());
    }
    bool PieceFlags(const BYTE* object,unsigned piece,const CaptureWorkspace& workspace,BYTE& flags)
    {
#ifndef TADR_MODEL_TEST
        constexpr size_t kPiecesOff=sizeof(Object3doStruct);
        constexpr size_t kPieceStride=sizeof(PrimitiveStruct);
        constexpr size_t kFlagsOff=offsetof(PrimitiveStruct,Flags);
#else
        constexpr size_t kPiecesOff=0x22,kPieceStride=0x36,kFlagsOff=0x28;
#endif
        if(workspace.pieces.empty())return Read(object,kPiecesOff+piece*kPieceStride+kFlagsOff,flags);
        flags=workspace.pieces[piece*kPieceStride+kFlagsOff];return true;
    }
#ifdef TADR_MODEL_TEST
    bool legacyStampWriter=false,legacyCanvasLengths=false;
#endif
    struct StampWriter
    {
        std::vector<BYTE>& bytes;size_t used,limit;bool direct;
        StampWriter(std::vector<BYTE>& output,size_t upper):bytes(output),used(output.size()),limit(used+upper),direct(BatchedCapture())
        {
#ifdef TADR_MODEL_TEST
            direct=direct && !legacyStampWriter;
#endif
            // Reuse warm storage, but do not reserve the worst-case per-face
            // image budget: that would make ordinary models exceed the fixed
            // workspace retention cap merely because textures are shared.
            if(direct)bytes.resize((std::min)(limit,(std::max)(bytes.capacity(),used+256)));
        }
        template<class T>void Put(const T& value)
        {
            if(direct)
            {
                size_t next=used+sizeof(value);if(next>limit)throw std::bad_alloc();
                if(next>bytes.size())bytes.resize((std::min)(limit,(std::max)(next,bytes.size()*2)));
                memcpy(bytes.data()+used,&value,sizeof(value));used=next;
            }
            else{Stamp(bytes,value);used=bytes.size();}
        }
        ~StampWriter(){if(direct)bytes.resize(used);}
    };
#ifndef TADR_MODEL_TEST
    struct FastAnimCollector
    {
        FastAnimFace faces[MaxFastAnimFaces]={};
        BYTE count=0;
        bool overflow=false;
    };
    bool VerifyFastAnimFaces(const FastAnimFace* animFaces,BYTE animCount,BYTE ownerColor)
    {
        __try
        {
            for(BYTE i=0;i<animCount;++i)
            {
                const auto* f=static_cast<const Face*>(animFaces[i].face);
                if(!f || (f->flags&1) || f->count!=4)return false;
                const Image* image=nullptr;
                if(!(f->flags&2))image=reinterpret_cast<const Image*>(f->stateA);
                else
                {
                    if(!f->sequence)return false;
                    WORD frameCount=0;memcpy(&frameCount,f->sequence,sizeof(frameCount));
                    if(!frameCount || frameCount>4096)return false;
                    const unsigned index=(f->flags&4)?ownerColor:(animFaces[i].cachedPiece?0u:static_cast<WORD>(f->stateA));
                    memcpy(&image,f->sequence+offsetof(FXGafStruct,FramePointers)+(index%frameCount)*8,sizeof(image));
                }
                if(image!=animFaces[i].expectedImage)return false;
            }
            return true;
        }
        __except(EXCEPTION_EXECUTE_HANDLER){return false;}
    }
#endif
    bool CurrentStamp(const BYTE* object,const std::vector<const Node*>& addresses,BYTE color,std::vector<BYTE>& stamp,uint64_t& poseIdentity,bool teamMaterial,CaptureWorkspace& workspace,const Node* stableSource=nullptr,void* animOut=nullptr,bool packAnimated=true)
    {
        ProfileTimer timer(captureProfile.stampTicks);
        unsigned base=0;if(!BasePiece(object,addresses.size(),base)){refusal="current model graph stamp: base piece";return false;}
        auto& nodes=workspace.nodes;nodes.resize(addresses.size());auto& images=workspace.images;images.clear();
        size_t upper=sizeof(base)+nodes.size()*(sizeof(NodeStamp)+1);
        for(size_t p=0;p<nodes.size();++p)
        {
            if(!Copy(addresses[p],&nodes[p],sizeof(Node))){refusal="current model graph stamp: node read";return false;}
            const Node& n=nodes[p];if(n.vertexCount<0 || n.vertexCount>16384 || n.faceCount<0 || n.faceCount>8192){refusal="current model graph stamp: node limits";return false;}
            upper+=static_cast<size_t>(n.faceCount)*(sizeof(FaceStamp)+sizeof(const Image*)+sizeof(ImageStamp));
        }
        StampWriter writer(stamp,upper);writer.Put(base);
        for(size_t p=0;p<nodes.size();++p)
        {
            const Node& n=nodes[p];
            if(BatchedCapture())
            {
                NodeStamp value={stableSource && p==0?stableSource:addresses[p],n.vertexCount,n.faceCount,n.selection,{n.offset[0],n.offset[1],n.offset[2]},n.vertices,n.faces,n.sibling,n.child};writer.Put(value);
            }
            else
            {
                writer.Put(stableSource && p==0?stableSource:addresses[p]);writer.Put(n.vertexCount);writer.Put(n.faceCount);writer.Put(n.selection);
                writer.Put(n.offset);writer.Put(n.vertices);writer.Put(n.faces);writer.Put(n.sibling);writer.Put(n.child);
            }
        }
        // Geometry/topology identity is independent of material animation and
        // engine scratch counters, so a texture change keeps valid pose history.
        poseIdentity=14695981039346656037ull;
        for(size_t n=0;n<writer.used;++n){poseIdentity^=stamp[n];poseIdentity*=1099511628211ull;}
        for(unsigned p=0;p<nodes.size();++p)
        {
            const Node& n=nodes[p];if(n.vertexCount<0 || n.vertexCount>16384 || n.faceCount<0 || n.faceCount>8192){refusal="current model graph stamp: node limits";return false;}
            BYTE flags=0;if(!PieceFlags(object,p,workspace,flags)){refusal="current model graph stamp: piece flags";return false;}
            BYTE cached=flags&2;writer.Put(cached); // body cache precedes live pieces
            int first=n.selection!=-1?1:0;auto& faceCopy=workspace.sourceFaces;faceCopy.clear();
            if(BatchedCapture() && first<n.faceCount){faceCopy.resize(n.faceCount-first);if(!Copy(static_cast<const Face*>(n.faces)+first,faceCopy.data(),faceCopy.size()*sizeof(Face))){refusal="current model graph stamp: face read";return false;}}
            std::vector<const Image*> animSeqFrames;
            for(int i=first;i<n.faceCount;++i)
            {
                Face f;if(BatchedCapture())f=faceCopy[i-first];else if(!Copy(static_cast<const Face*>(n.faces)+i,&f,sizeof(f))){refusal="current model graph stamp: face read";return false;}
                BYTE index=static_cast<BYTE>(f.color),materialFlags=static_cast<BYTE>(f.flags&7);
                if(BatchedCapture()){FaceStamp value={index,f.count,f.indices,materialFlags};writer.Put(value);}
                else {writer.Put(index);writer.Put(f.count);writer.Put(f.indices);writer.Put(materialFlags);}
                if((f.flags&1) || f.count!=4)continue;
                uint64_t seqHash=0;
                const bool allowAnimPack=packAnimated && teamMaterial && !(flags&2) && (f.flags&2) && !(f.flags&4)
#ifdef TADR_MODEL_TEST
                    && !legacyAssets
#endif
                    ;
                if(allowAnimPack && CanPackAnimatedSequence(f,animSeqFrames,&seqHash))
                {
                    // Packable animated sequence: stamp sequence identity + all frame headers
                    // once (13 bytes <= sizeof(Image*)+sizeof(ImageStamp)) so animation ticks
                    // never invalidate the mesh cache.
                    const BYTE animTag=0xFEu;
                    writer.Put(animTag);writer.Put(f.sequence);writer.Put(seqHash);
                    continue;
                }
                const Image* image=nullptr;if(!TextureFrame(f,color,(flags&2)!=0,image,teamMaterial)){refusal="current model graph stamp: texture frame";return false;}
#ifndef TADR_MODEL_TEST
                if(animOut && (f.flags&2) && !(teamMaterial && (f.flags&4)))
                {
                    auto* collector=static_cast<FastAnimCollector*>(animOut);
                    if(collector->count<MaxFastAnimFaces)collector->faces[collector->count++]={static_cast<const Face*>(n.faces)+i,image,static_cast<BYTE>(flags&2)};
                    else collector->overflow=true;
                }
#endif
                writer.Put(image); // Effective frame, never its animation timer.
                if(!image || images.Find(image)!=images.size())continue;
                Image frame;if(!Copy(image,&frame,sizeof(frame))){refusal="current model graph stamp: image read";return false;}
                if(BatchedCapture()){ImageStamp value={frame.width,frame.height,frame.compressed,frame.children,frame.pixels};writer.Put(value);}
                else {writer.Put(frame.width);writer.Put(frame.height);writer.Put(frame.compressed);writer.Put(frame.children);writer.Put(frame.pixels);}images.Add(image);
            }
        }
        return true;
    }
    bool SharedEffects()
    {
#ifdef TADR_MODEL_TEST
        return !legacyEffectTemplates && !legacyAssets && !legacyCapturePipeline;
#else
        return true;
#endif
    }
    // Small solid weapon/effect templates are identified by ALL current values,
    // not a transient Node address. Textured/large inputs keep the original path.
    bool SolidEffectStamp(const Node& node,std::vector<BYTE>& stamp)
    {
        ProfileTimer timer(captureProfile.stampTicks);stamp.clear();if(node.vertexCount<1 || node.vertexCount>64 || node.faceCount<1 || node.faceCount>64)return false;
        DWORD tag=0x314C4F53;Stamp(stamp,tag);Stamp(stamp,node.vertexCount);Stamp(stamp,node.faceCount);Stamp(stamp,node.selection);
        int vertices[64*3];size_t count=static_cast<size_t>(node.vertexCount)*3;
        if(!Copy(node.vertices,vertices,count*sizeof(int)))return false;
        const BYTE* raw=reinterpret_cast<const BYTE*>(vertices);stamp.insert(stamp.end(),raw,raw+count*sizeof(int));
        for(int n=node.selection!=-1?1:0;n<node.faceCount;++n)
        {
            Face f;if(!Copy(static_cast<const Face*>(node.faces)+n,&f,sizeof(f)) || f.count>32)return false;
            if(!(f.flags&1) && f.count==4)return false;
            BYTE color=static_cast<BYTE>(f.color),flags=static_cast<BYTE>(f.flags&7);Stamp(stamp,color);Stamp(stamp,f.count);Stamp(stamp,flags);
            if(f.count<3)continue;WORD indices[32];if(!Copy(f.indices,indices,f.count*sizeof(WORD)))return false;
            for(int j=0;j<f.count;++j)if(indices[j]>=node.vertexCount)return false;
            raw=reinterpret_cast<const BYTE*>(indices);stamp.insert(stamp.end(),raw,raw+f.count*sizeof(WORD));
        }
        return true;
    }
    bool SmallEffectGeometry(const Node& node,std::vector<BYTE>& stamp)
    {
        ProfileTimer timer(captureProfile.stampTicks);DWORD tag=0x314F4547;Stamp(stamp,tag);
        int vertices[64*3];size_t count=static_cast<size_t>(node.vertexCount)*3;
        if(!Copy(node.vertices,vertices,count*sizeof(int)))return false;
        const BYTE* raw=reinterpret_cast<const BYTE*>(vertices);stamp.insert(stamp.end(),raw,raw+count*sizeof(int));
        for(int n=node.selection!=-1?1:0;n<node.faceCount;++n)
        {
            Face f;if(!Copy(static_cast<const Face*>(node.faces)+n,&f,sizeof(f)) || f.count>32)return false;
            if(f.count<3)continue;WORD indices[32];if(!Copy(f.indices,indices,f.count*sizeof(WORD)))return false;
            for(int j=0;j<f.count;++j)if(indices[j]>=node.vertexCount)return false;
            raw=reinterpret_cast<const BYTE*>(indices);stamp.insert(stamp.end(),raw,raw+f.count*sizeof(WORD));
        }
        return true;
    }
#ifdef TADR_MODEL_TEST
    __declspec(noinline) bool EffectFromOtherStack(const void* source,HardwareFrameBridge::Unit& output)
    {
        volatile BYTE separation[4096];separation[0]=1;
        bool good=ModelCapture::CaptureEffect(source,{{0,0,0}},output);separation[4095]=separation[0];return good && separation[4095]==1;
    }
#endif
    // Ear clipping on the face's dominant plane; handles concave flat polygons.
#ifdef TADR_MODEL_TEST
    bool TriangulateR31(const std::vector<UnitPose::Vec3>& points,std::vector<unsigned>& result)
    {
        if(points.size()<3 || points.size()>32)return false;
        UnitPose::Vec3 n;
        for(size_t i=0;i<points.size();++i){auto a=points[i],b=points[(i+1)%points.size()];n.x+=(a.y-b.y)*(a.z+b.z);n.y+=(a.z-b.z)*(a.x+b.x);n.z+=(a.x-b.x)*(a.y+b.y);}
        int drop=fabsf(n.x)>fabsf(n.y)?0:1;if(fabsf(n.z)>(drop==0?fabsf(n.x):fabsf(n.y)))drop=2;
        auto xy=[&](unsigned i){const auto& p=points[i];return std::array<float,2>{drop==0?p.y:p.x,drop==2?p.y:p.z};};
        auto cross=[&](unsigned i,unsigned j,unsigned k){auto a=xy(i),b=xy(j),c=xy(k);return (b[0]-a[0])*(c[1]-a[1])-(b[1]-a[1])*(c[0]-a[0]);};
        float area=0;for(unsigned i=0;i<points.size();++i){auto a=xy(i),b=xy((i+1)%points.size());area+=a[0]*b[1]-a[1]*b[0];}
        if(fabsf(area)<1e-8f)return true;float sign=area>0?1.f:-1.f;
#ifdef TADR_MODEL_TEST
        bool fast=!legacyAssets;
#else
        constexpr bool fast=true;
#endif
        if(fast && points.size()==3){result.insert(result.end(),{0,1,2});return true;}
        if(fast && points.size()==4 && cross(3,0,1)*sign>1e-8f && cross(0,1,2)*sign>1e-8f && cross(1,2,3)*sign>1e-8f && cross(2,3,0)*sign>1e-8f)
        {result.insert(result.end(),{3,0,1,1,2,3});return true;}
        std::vector<unsigned> ring(points.size());for(unsigned i=0;i<ring.size();++i)ring[i]=i;
        while(ring.size()>3)
        {
            bool cut=false;for(size_t i=0;i<ring.size();++i)
            {
                unsigned a=ring[(i+ring.size()-1)%ring.size()],b=ring[i],c=ring[(i+1)%ring.size()];
                if(cross(a,b,c)*sign<=1e-8f)continue;bool inside=false;
                for(unsigned p:ring)if(p!=a && p!=b && p!=c && cross(a,b,p)*sign>=0 && cross(b,c,p)*sign>=0 && cross(c,a,p)*sign>=0){inside=true;break;}
                if(inside)continue;result.insert(result.end(),{a,b,c});ring.erase(ring.begin()+i);cut=true;break;
            }
            if(!cut)return false;
        }
        result.insert(result.end(),ring.begin(),ring.end());return true;
    }
#endif
    bool Triangulate(const std::vector<UnitPose::Vec3>& points,std::vector<unsigned>& result)
    {
        if(points.size()<3 || points.size()>32)return false;
        UnitPose::Vec3 n;
        for(size_t i=0;i<points.size();++i){auto a=points[i],b=points[(i+1)%points.size()];n.x+=(a.y-b.y)*(a.z+b.z);n.y+=(a.z-b.z)*(a.x+b.x);n.z+=(a.x-b.x)*(a.y+b.y);}
        int drop=fabsf(n.x)>fabsf(n.y)?0:1;if(fabsf(n.z)>(drop==0?fabsf(n.x):fabsf(n.y)))drop=2;
        auto xy=[&](unsigned i){const auto& p=points[i];return std::array<float,2>{drop==0?p.y:p.x,drop==2?p.y:p.z};};
        auto cross=[&](unsigned i,unsigned j,unsigned k){auto a=xy(i),b=xy(j),c=xy(k);return (b[0]-a[0])*(c[1]-a[1])-(b[1]-a[1])*(c[0]-a[0]);};
        float area=0;for(unsigned i=0;i<points.size();++i){auto a=xy(i),b=xy((i+1)%points.size());area+=a[0]*b[1]-a[1]*b[0];}
        if(fabsf(area)<1e-8f)return true;float sign=area>0?1.f:-1.f;
#ifdef TADR_MODEL_TEST
        bool fast=!legacyAssets;
#else
        constexpr bool fast=true;
#endif
        if(fast && points.size()==3){result.insert(result.end(),{0,1,2});return true;}
        if(fast && points.size()==4 && cross(3,0,1)*sign>1e-8f && cross(0,1,2)*sign>1e-8f && cross(1,2,3)*sign>1e-8f && cross(2,3,0)*sign>1e-8f)
        {result.insert(result.end(),{3,0,1,1,2,3});return true;}
        std::vector<unsigned> ring(points.size());for(unsigned i=0;i<ring.size();++i)ring[i]=i;
        // Retail assets may repeat a corner or retain a collinear boundary
        // vertex. Remove only zero-area boundary steps, retaining original
        // corner indices for quad texture mapping. Never fan a failed polygon.
        bool reduced=true;
        while(reduced && ring.size()>3)
        {
            reduced=false;for(size_t at=0;at<ring.size();++at)
            {
                unsigned a=ring[(at+ring.size()-1)%ring.size()],b=ring[at],c=ring[(at+1)%ring.size()];auto x=xy(a),y=xy(b),z=xy(c);
                float abx=y[0]-x[0],aby=y[1]-x[1],bcx=z[0]-y[0],bcy=z[1]-y[1];
                if((abx==0 && aby==0) || (bcx==0 && bcy==0) || (fabsf(cross(a,b,c))<=1e-8f && abx*bcx+aby*bcy>=0))
                {ring.erase(ring.begin()+at);reduced=true;break;}
            }
        }
        while(ring.size()>3)
        {
            bool cut=false;for(size_t i=0;i<ring.size();++i)
            {
                unsigned a=ring[(i+ring.size()-1)%ring.size()],b=ring[i],c=ring[(i+1)%ring.size()];
                if(cross(a,b,c)*sign<=1e-8f)continue;bool inside=false;
                for(unsigned p:ring)if(p!=a && p!=b && p!=c && cross(a,b,p)*sign>1e-8f && cross(b,c,p)*sign>1e-8f && cross(c,a,p)*sign>1e-8f){inside=true;break;}
                if(inside)continue;result.insert(result.end(),{a,b,c});ring.erase(ring.begin()+i);cut=true;break;
            }
            if(!cut)return false;
        }
        result.insert(result.end(),ring.begin(),ring.end());return true;
    }
#include "ModelSolidTessellation.inl"
#ifdef TADR_MODEL_TEST
    bool LegacyBuild(const BYTE* object,const std::vector<const Node*>& addresses,BYTE color,Asset& asset,bool teamMaterial=true,bool unitLighting=true)
    {
        auto mesh=std::make_shared<GpuModels::Mesh>();mesh->skeleton.joints.resize(addresses.size());
        if(!BasePiece(object,addresses.size(),mesh->skeleton.base))return false;
        std::vector<Node> nodes(addresses.size());
        for(unsigned p=0;p<nodes.size();++p)
        {
            if(!ReadOwned(addresses[p],nodes[p]))return false;
            for(int axis=0;axis<3;++axis)mesh->skeleton.joints[p].offset[axis]=nodes[p].offset[axis];
        }
        for(unsigned p=0;p<nodes.size();++p)
        {
            const Node* child=nodes[p].child;
            for(unsigned count=0;child && count<nodes.size();++count)
            {
                auto found=std::find(addresses.begin(),addresses.end(),child);if(found==addresses.end())return false;
                size_t at=found-addresses.begin();if(mesh->skeleton.joints[at].parent!=-1)return false;
                mesh->skeleton.joints[at].parent=p;child=nodes[at].sibling;
            }
            if(child)return false;
        }
        if(!UnitPose::Validate(mesh->skeleton))return false;
        struct Tile {const Image* source;Image image;unsigned x,y;std::vector<BYTE> pixels;};
        std::vector<Tile> tiles;unsigned shelfX=0,shelfY=0,shelfHeight=0;
        // Cached body pieces are painted before live pieces; each pass walks
        // backwards. Coplanar team-colour trims must win the same ties as retail.
        for(unsigned order=0;order<nodes.size()*2;++order)
        {
            unsigned p=static_cast<unsigned>(nodes.size())-1-order%static_cast<unsigned>(nodes.size());
#ifndef TADR_MODEL_TEST
            BYTE flags=0;if(!Read(object,sizeof(Object3doStruct)+p*sizeof(PrimitiveStruct)+offsetof(PrimitiveStruct,Flags),flags))return false;
#else
            BYTE flags=0;if(!Read(object,0x22+p*0x36+0x28,flags))return false;
#endif
            if(!!(flags&2)!=(order<nodes.size()))continue;
            const Node& node=nodes[p];if(node.vertexCount<0 || node.vertexCount>16384 || node.faceCount<0 || node.faceCount>8192)return false;
            std::vector<int> raw(node.vertexCount*3);if(!raw.empty() && !Copy(node.vertices,raw.data(),raw.size()*sizeof(int)))return false;
            bool needNormals=unitLighting && teamMaterial && (flags&2);
            std::vector<UnitPose::Vec3> vertices(node.vertexCount),normals(needNormals?node.vertexCount:0);std::vector<unsigned> counts(needNormals?node.vertexCount:0,0);
            for(int j=0;j<node.vertexCount;++j)vertices[j]={raw[j*3]/65536.f,raw[j*3+1]/65536.f,raw[j*3+2]/65536.f};
            struct OwnedFace {Face face;std::vector<WORD> indices;};std::vector<OwnedFace> faces;
            for(int f=node.selection!=-1?1:0;f<node.faceCount;++f)
            {
                OwnedFace owned;if(!ReadOwned(static_cast<const Face*>(node.faces)+f,owned.face))return false;
                if(owned.face.count<3)continue;if(owned.face.count>32)return false;
                owned.indices.resize(owned.face.count);if(!Copy(owned.face.indices,owned.indices.data(),owned.indices.size()*2))return false;
                for(WORD index:owned.indices)if(index>=vertices.size())return false;
                if(needNormals)
                {
                    ++captureProfile.normalFaces;auto n=Cross(Sub(vertices[owned.indices[1]],vertices[owned.indices[0]]),Sub(vertices[owned.indices[2]],vertices[owned.indices[0]]));
                    float length=sqrtf(Dot(n,n));if(length>1e-6f){n.x/=-length;n.y/=-length;n.z/=-length;}else n={0,1,0};
                    for(WORD index:owned.indices){normals[index].x+=n.x;normals[index].y+=n.y;normals[index].z+=n.z;++counts[index];}
                }
                else if(unitLighting && teamMaterial)++captureProfile.uncachedNormalFacesSkipped;
                faces.push_back(std::move(owned));
            }
            for(size_t j=0;j<normals.size();++j)if(counts[j]){normals[j].x/=counts[j];normals[j].y/=counts[j];normals[j].z/=counts[j];}
            for(const auto& owned:faces)
            {
                const Face& f=owned.face;bool textured=!(f.flags&1);if(textured && owned.indices.size()!=4)continue;
                const Image* image=nullptr;Tile* tile=nullptr;
                if(textured)
                {
                    if(!TextureFrame(f,color,(flags&2)!=0,image,teamMaterial))return false;if(!image)continue;
                    auto found=std::find_if(tiles.begin(),tiles.end(),[&](const Tile& t){return t.source==image;});
                    if(found==tiles.end())
                    {
                        Tile t={};t.source=image;if(!ReadOwned(image,t.image) || !t.image.width || !t.image.height || t.image.width>512 || t.image.height>512 || t.image.compressed || t.image.children)return false;
                        if(shelfX+t.image.width>512){shelfX=0;shelfY+=shelfHeight;shelfHeight=0;}
                        t.x=shelfX;t.y=shelfY;shelfX+=t.image.width;shelfHeight=(std::max)(shelfHeight,static_cast<unsigned>(t.image.height));
                        if(shelfY+shelfHeight>8192)return false;t.pixels.resize(t.image.width*t.image.height);
                        if(!Copy(t.image.pixels,t.pixels.data(),t.pixels.size()))return false;
                        tiles.push_back(std::move(t));tile=&tiles.back();
                    }
                    else tile=&*found;
                }
                std::vector<UnitPose::Vec3> polygon;for(WORD index:owned.indices)polygon.push_back(vertices[index]);
                // Owner-colour material is not automatically a decal. Sloping
                // wings/doors must keep physical depth; only a flat badge plane
                // needs the retail subpixel-height tie allowance.
                bool flatBadge=unitLighting && teamMaterial && (f.flags&4);
                for(const auto& vertex:polygon)if(fabsf(vertex.y-polygon[0].y)>1.f/65536.f)flatBadge=false;
                std::vector<unsigned> order;if(!Triangulate(polygon,order))return false;
                float qa=-1,qb=1;
                if(textured)
                {
                    auto e=Sub(polygon[1],polygon[0]),g=Sub(polygon[3],polygon[0]),d=Sub(polygon[2],polygon[0]);
                    float ee=Dot(e,e),gg=Dot(g,g),eg=Dot(e,g),det=ee*gg-eg*eg;
                    if(det>1e-6f*ee*gg){float av=(Dot(d,e)*gg-Dot(d,g)*eg)/det,bv=(Dot(d,g)*ee-Dot(d,e)*eg)/det;if(av>1.f/64 && bv>1.f/64 && av+bv>1+1.f/64){qa=av;qb=bv;}}
                }
                for(size_t at=0;at<order.size();++at)
                {
                    unsigned corner=order[at];
                    GpuModels::Vertex v;v.position=polygon[corner];v.normal=needNormals?normals[owned.indices[corner]]:UnitPose::Vec3{0,1,0};v.piece=static_cast<float>(p);v.index=static_cast<float>(f.color&255);
                    v.bary[at%3]=1;
                    for(unsigned edge=0;edge<3;++edge)
                    {
                        unsigned a=order[at-at%3+(edge+1)%3],b=order[at-at%3+(edge+2)%3];
                        v.boundary[edge]=((a+1)%polygon.size()==b || (b+1)%polygon.size()==a)?1.f:0.f;
                    }
                    v.u=(corner==1 || corner==2)?1.f:0.f;v.v=(corner>=2)?1.f:0.f;
                    v.qx=corner==1?1.f:corner==2?qa:0.f;v.qy=corner==3?1.f:corner==2?qb:0.f;v.qa=qa;v.qb=qb;
                    if(tile){v.rx=static_cast<float>(tile->x);v.ry=static_cast<float>(tile->y);v.rw=tile->image.width;v.rh=tile->image.height;v.textured=flatBadge?2.f:1.f;}
                    mesh->vertices.push_back(v);if(mesh->vertices.size()>262144)return false;
                }
            }
        }
        mesh->atlasWidth=512;mesh->atlasHeight=(std::max)(1u,shelfY+shelfHeight);mesh->atlas.assign(mesh->atlasWidth*mesh->atlasHeight,0);
        for(const Tile& t:tiles)for(unsigned y=0;y<t.image.height;++y)memcpy(mesh->atlas.data()+(t.y+y)*512+t.x,t.pixels.data()+y*t.image.width,t.image.width);
        mesh->pieceRadius.resize(nodes.size(),0);
        for(const auto& vertex:mesh->vertices){auto& radius=mesh->pieceRadius[static_cast<size_t>(vertex.piece)];radius=(std::max)(radius,sqrtf(Dot(vertex.position,vertex.position)));}
        asset.mesh=std::move(mesh);return true;
    }
#endif
    bool Build(const BYTE* object,const std::vector<const Node*>& addresses,BYTE color,Asset& asset,bool teamMaterial,CaptureWorkspace& workspace,bool unitLighting=true)
    {
        ProfileTimer timer(captureProfile.buildTicks);
#ifdef TADR_MODEL_TEST
        if(legacyAssets)return LegacyBuild(object,addresses,color,asset,teamMaterial,unitLighting);
#endif
        auto mesh=std::make_shared<GpuModels::Mesh>();mesh->skeleton.joints.resize(addresses.size());
        if(!BasePiece(object,addresses.size(),mesh->skeleton.base))return false;
        auto& nodes=workspace.nodes;nodes.resize(addresses.size());
        for(unsigned p=0;p<nodes.size();++p)
        {
            if(!ReadOwned(addresses[p],nodes[p]))return false;
            for(int axis=0;axis<3;++axis)mesh->skeleton.joints[p].offset[axis]=nodes[p].offset[axis];
        }
        for(unsigned p=0;p<nodes.size();++p)
        {
            const Node* child=nodes[p].child;
            for(unsigned count=0;child && count<nodes.size();++count)
            {
                auto found=std::find(addresses.begin(),addresses.end(),child);if(found==addresses.end())return false;
                size_t at=found-addresses.begin();if(mesh->skeleton.joints[at].parent!=-1)return false;
                mesh->skeleton.joints[at].parent=p;child=nodes[at].sibling;
            }
            if(child)return false;
        }
        if(!UnitPose::Validate(mesh->skeleton))return false;
        struct Tile {const Image* source;Image image;unsigned x,y;size_t pixelOffset;};
        std::vector<Tile> tiles;auto& tileImages=workspace.images;tileImages.clear();workspace.tilePixels.clear();auto& polygon=workspace.polygon;auto& triangleOrder=workspace.order;unsigned shelfX=0,shelfY=0,shelfHeight=0;
        // Cached body pieces are painted before live pieces; each pass walks
        // backwards. Coplanar team-colour trims must win the same ties as retail.
        for(unsigned order=0;order<nodes.size()*2;++order)
        {
            unsigned p=static_cast<unsigned>(nodes.size())-1-order%static_cast<unsigned>(nodes.size());
            BYTE flags=0;if(!PieceFlags(object,p,workspace,flags))return false;
            if(!!(flags&2)!=(order<nodes.size()))continue;
            const Node& node=nodes[p];if(node.vertexCount<0 || node.vertexCount>16384 || node.faceCount<0 || node.faceCount>8192)return false;
            auto& raw=workspace.raw;raw.resize(node.vertexCount*3);if(!raw.empty() && !Copy(node.vertices,raw.data(),raw.size()*sizeof(int)))return false;
            // Cache is part of the mesh stamp. Recaching rebuilds normals;
            // dont-shade alone does not, so a later shade opcode can reuse them.
            bool needNormals=unitLighting && teamMaterial && (flags&2);
            auto& vertices=workspace.vertices;vertices.resize(node.vertexCount);auto& normals=workspace.normals;normals.assign(needNormals?node.vertexCount:0,{});auto& counts=workspace.counts;counts.assign(needNormals?node.vertexCount:0,0);
            for(int j=0;j<node.vertexCount;++j)vertices[j]={raw[j*3]/65536.f,raw[j*3+1]/65536.f,raw[j*3+2]/65536.f};
            auto& faces=workspace.faces;faces.clear();faces.reserve(node.faceCount);
            for(int f=node.selection!=-1?1:0;f<node.faceCount;++f)
            {
                OwnedCaptureFace owned;if(!ReadOwned(static_cast<const Face*>(node.faces)+f,owned.face))return false;
                if(owned.face.count<3)continue;if(owned.face.count>32)return false;
                owned.count=owned.face.count;owned.sourceIndex=static_cast<uint16_t>(f);if(!Copy(owned.face.indices,owned.indices.data(),owned.count*2))return false;
                for(unsigned k=0;k<owned.count;++k)if(owned.indices[k]>=vertices.size())return false;
                if(needNormals)
                {
                    ++captureProfile.normalFaces;auto n=Cross(Sub(vertices[owned.indices[1]],vertices[owned.indices[0]]),Sub(vertices[owned.indices[2]],vertices[owned.indices[0]]));
                    float length=sqrtf(Dot(n,n));if(length>1e-6f){n.x/=-length;n.y/=-length;n.z/=-length;}else n={0,1,0};
                    for(unsigned k=0;k<owned.count;++k){WORD index=owned.indices[k];normals[index].x+=n.x;normals[index].y+=n.y;normals[index].z+=n.z;++counts[index];}
                }
                else if(unitLighting && teamMaterial)++captureProfile.uncachedNormalFacesSkipped;
                faces.push_back(std::move(owned));
            }
            for(size_t j=0;j<normals.size();++j)if(counts[j]){normals[j].x/=counts[j];normals[j].y/=counts[j];normals[j].z/=counts[j];}
            auto packImageTile=[&](const Image* img,Tile*& outTile)->bool
            {
                size_t found=tileImages.Find(img);
                if(found==tileImages.size())
                {
                    Tile t={};t.source=img;if(!ReadOwned(img,t.image) || !t.image.width || !t.image.height || t.image.width>512 || t.image.height>512 || t.image.compressed || t.image.children)return false;
                    if(shelfX+t.image.width>512){shelfX=0;shelfY+=shelfHeight;shelfHeight=0;}
                    t.x=shelfX;t.y=shelfY;shelfX+=t.image.width;shelfHeight=(std::max)(shelfHeight,static_cast<unsigned>(t.image.height));
                    if(shelfY+shelfHeight>8192)return false;t.pixelOffset=workspace.tilePixels.size();workspace.tilePixels.resize(t.pixelOffset+static_cast<size_t>(t.image.width)*t.image.height);
                    if(!Copy(t.image.pixels,workspace.tilePixels.data()+t.pixelOffset,static_cast<size_t>(t.image.width)*t.image.height))return false;
                    tiles.push_back(std::move(t));tileImages.Add(img);outTile=&tiles.back();
                }
                else outTile=&tiles[found];
                return true;
            };
            std::vector<const Image*> animSeqFrames;
            for(const auto& owned:faces)
            {
                const Face& f=owned.face;bool textured=!(f.flags&1);if(textured && owned.count!=4)continue;
                const Image* image=nullptr;Tile* tile=nullptr;
                bool animatedPack=false;
                GpuModels::Mesh::AnimatedFace animFace;
                if(textured)
                {
                    if(unitLighting && teamMaterial && !(flags&2) && (f.flags&2) && !(f.flags&4) && CanPackAnimatedSequence(f,animSeqFrames))
                    {
                        animFace.pieceIndex=static_cast<uint16_t>(p);
                        animFace.faceIndex=owned.sourceIndex;
                        animFace.frames.reserve(animSeqFrames.size());
                        for(const Image* seqImg:animSeqFrames)
                        {
                            Tile* seqTile=nullptr;
                            if(!packImageTile(seqImg,seqTile))return false;
                            animFace.frames.push_back({static_cast<float>(seqTile->x),static_cast<float>(seqTile->y),static_cast<float>(seqTile->image.width),static_cast<float>(seqTile->image.height)});
                        }
                        animatedPack=true;
                    }
                    else
                    {
                        if(!TextureFrame(f,color,(flags&2)!=0,image,teamMaterial))return false;if(!image)continue;
                        if(!packImageTile(image,tile))return false;
                    }
                }
                polygon.clear();polygon.reserve(32);for(unsigned k=0;k<owned.count;++k)polygon.push_back(vertices[owned.indices[k]]);
                // Owner-colour material is not automatically a decal. Sloping
                // wings/doors must keep physical depth; only a flat badge plane
                // needs the retail subpixel-height tie allowance.
                bool flatBadge=unitLighting && teamMaterial && (f.flags&4);
                for(const auto& vertex:polygon)if(fabsf(vertex.y-polygon[0].y)>1.f/65536.f)flatBadge=false;
                triangleOrder.clear();if(!Triangulate(polygon,triangleOrder))
                {
                    UnitPose::Vec3 average;for(unsigned k=0;k<owned.count;++k)if(owned.indices[k]<normals.size()){average.x+=normals[owned.indices[k]].x;average.y+=normals[owned.indices[k]].y;average.z+=normals[owned.indices[k]].z;}
                    float divisor=static_cast<float>(owned.count);average.x/=divisor;average.y/=divisor;average.z/=divisor;
                    if(textured || !TessellateSolid(polygon,p,static_cast<BYTE>(f.color),average,mesh->vertices))return false;continue;
                }
                float qa=-1,qb=1;
                if(textured)
                {
                    auto e=Sub(polygon[1],polygon[0]),g=Sub(polygon[3],polygon[0]),d=Sub(polygon[2],polygon[0]);
                    float ee=Dot(e,e),gg=Dot(g,g),eg=Dot(e,g),det=ee*gg-eg*eg;
                    if(det>1e-6f*ee*gg){float av=(Dot(d,e)*gg-Dot(d,g)*eg)/det,bv=(Dot(d,g)*ee-Dot(d,e)*eg)/det;if(av>1.f/64 && bv>1.f/64 && av+bv>1+1.f/64){qa=av;qb=bv;}}
                }
                if(animatedPack)
                {
                    animFace.templateStart=static_cast<uint32_t>(mesh->animTemplates.size());
                    animFace.templateCount=static_cast<uint32_t>(triangleOrder.size());
                }
                auto& targetVerts=animatedPack?mesh->animTemplates:mesh->vertices;
                for(size_t at=0;at<triangleOrder.size();++at)
                {
                    unsigned corner=triangleOrder[at];
                    GpuModels::Vertex v;v.position=polygon[corner];v.normal=needNormals?normals[owned.indices[corner]]:UnitPose::Vec3{0,1,0};v.piece=static_cast<float>(p);v.index=static_cast<float>(f.color&255);
                    v.bary[at%3]=1;
                    for(unsigned edge=0;edge<3;++edge)
                    {
                        unsigned a=triangleOrder[at-at%3+(edge+1)%3],b=triangleOrder[at-at%3+(edge+2)%3];
                        v.boundary[edge]=PolygonBoundary(polygon,a,b)?1.f:0.f;
                    }
                    v.u=(corner==1 || corner==2)?1.f:0.f;v.v=(corner>=2)?1.f:0.f;
                    v.qx=corner==1?1.f:corner==2?qa:0.f;v.qy=corner==3?1.f:corner==2?qb:0.f;v.qa=qa;v.qb=qb;
                    if(animatedPack)
                    {
                        const auto& r0=animFace.frames[0];
                        v.rx=r0.rx;v.ry=r0.ry;v.rw=r0.rw;v.rh=r0.rh;v.textured=flatBadge?2.f:1.f;
                    }
                    else if(tile){v.rx=static_cast<float>(tile->x);v.ry=static_cast<float>(tile->y);v.rw=tile->image.width;v.rh=tile->image.height;v.textured=flatBadge?2.f:1.f;}
                    targetVerts.push_back(v);if(mesh->vertices.size()+mesh->animTemplates.size()>262144)return false;
                }
                if(animatedPack && !triangleOrder.empty())mesh->animatedFaces.push_back(std::move(animFace));
            }
        }
        unsigned usedWidth=1;for(const auto& tile:tiles)usedWidth=(std::max)(usedWidth,tile.x+tile.image.width);
        mesh->atlasWidth=1;while(mesh->atlasWidth<usedWidth)mesh->atlasWidth*=2;
#ifdef TADR_MODEL_TEST
        if(legacyAssets)mesh->atlasWidth=512;
#endif
        mesh->atlasHeight=(std::max)(1u,shelfY+shelfHeight);mesh->atlas.assign(mesh->atlasWidth*mesh->atlasHeight,0);
        for(const Tile& t:tiles)for(unsigned y=0;y<t.image.height;++y)memcpy(mesh->atlas.data()+(t.y+y)*mesh->atlasWidth+t.x,workspace.tilePixels.data()+t.pixelOffset+y*t.image.width,t.image.width);
        mesh->pieceRadius.resize(nodes.size(),0);
        for(const auto& vertex:mesh->vertices){auto& radius=mesh->pieceRadius[static_cast<size_t>(vertex.piece)];radius=(std::max)(radius,sqrtf(Dot(vertex.position,vertex.position)));}
        for(const auto& vertex:mesh->animTemplates){auto& radius=mesh->pieceRadius[static_cast<size_t>(vertex.piece)];radius=(std::max)(radius,sqrtf(Dot(vertex.position,vertex.position)));}
        asset.mesh=std::move(mesh);return true;
    }
    bool Canvas(const GpuModels::Instance& i,unsigned& width,unsigned& height,int& hotX,int& hotY)
    {
        // Rigid turns preserve length. The path's maximum offset/MOVE lengths
        // plus the piece's rest sphere bound EVERY interpolated orientation,
        // not merely the two endpoint boxes. No vertices are posed on the CPU.
        float radius=0;const auto& skeleton=i.mesh->skeleton;
        if(skeleton.joints.size()>UnitPose::MaxPieces)return false;
        float lengths[UnitPose::MaxPieces];bool ready[UnitPose::MaxPieces]={};
        auto length=[&](int joint,const UnitPose::Sample& sample)
        {
            double sum=0;for(unsigned axis=0;axis<3;++axis){double v=(static_cast<int64_t>(skeleton.joints[joint].offset[axis])+static_cast<int64_t>(sample.pieces[joint].move[axis]))/65536.0;sum+=v*v;}return static_cast<float>(sqrt(sum));
        };
        for(size_t p=0;p<skeleton.joints.size();++p)
        {
            if(!(i.current.pieces[p].flags&1))continue;
            float bound=i.mesh->pieceRadius[p];int joint=static_cast<int>(p);
            for(unsigned depth=0;joint>=0 && depth<skeleton.joints.size();++depth)
            {
                bool reuse=true;
#ifdef TADR_MODEL_TEST
                reuse=!legacyCanvasLengths;
#endif
                if(!reuse || !ready[joint]){float value=length(joint,i.current);if(i.previous)value=(std::max)(value,length(joint,*i.previous));lengths[joint]=value;ready[joint]=true;}
                float r=lengths[joint];bound+=r;joint=skeleton.joints[joint].parent;
            }
            radius=(std::max)(radius,bound);
        }
        if(!std::isfinite(radius) || radius>900)return false;
        hotX=static_cast<int>(ceilf(radius))+2;hotY=static_cast<int>(ceilf(radius*1.118034f))+2;
        width=hotX*2;height=hotY*2;return width && height && width<=2048 && height<=2048;
    }
}
namespace ModelCapture
{
    void BeginFrame()
    {
        std::lock_guard<std::recursive_mutex> lock(captureMutex);
        assetFramePending=true;
#ifndef TADR_MODEL_TEST
        framePaletteValid=false;
        frameBlendTableValid=false;
        frameShadeTableValid=false;
        frameShadeTableSource=nullptr;
#endif
    }
    CaptureProfile Profile()
    {
        std::lock_guard<std::recursive_mutex> lock(captureMutex);auto result=captureProfile;result.entries=assets.size();result.bytes=assetBytes;result.unitBytes=assetDomainBytes[0];result.effectBytes=assetDomainBytes[1];result.weakBytes=weakAssetBytes;
        for(const auto& workspace:captureWorkspaces)result.workspaceBytes+=workspace.Bytes();return result;
    }
    bool ReadActivePalette(const BYTE* main,DWORD* out)
    {
#if HARDWARE_RENDERER_ENABLE && !defined(TADR_MODEL_TEST)
        if(TDrawDisplayCopyPalette(out))return true;
#endif
#ifndef TADR_MODEL_TEST
        if(!main)main=reinterpret_cast<const BYTE*>(*TAmainStruct_PtrPtr);
        return main && Copy(reinterpret_cast<const TAdynmemStruct*>(main)->WorldPalette,out,256*sizeof(DWORD));
#else
        return (main || Read(reinterpret_cast<const void*>(0x511DE8),0,main)) && main && Copy(main+0x143A7,out,256*sizeof(DWORD));
#endif
    }
    bool WorldPalette(DWORD* palette)
    {
        std::lock_guard<std::recursive_mutex> lock(captureMutex);if(!inGame || !palette || (gameThread && gameThread!=GetCurrentThreadId()))return false;
        const BYTE* main=nullptr;
#ifdef TADR_MODEL_TEST
        main=testRoot;
#endif
        return ReadActivePalette(main,palette);
    }
    void ZeroShade(unsigned level){zeroShade=(std::min)(31u,level);}
    const char* LastRefusal(){return refusal;}
    bool ShadowGeometrySafe(const void* object)
    {
        DWORD count=0;if(!Read(object,0,count) || count>256)return false;
        for(DWORD p=0;p<count;++p)
        {
#ifndef TADR_MODEL_TEST
            const BYTE* piece=static_cast<const BYTE*>(object)+sizeof(Object3doStruct)+p*sizeof(PrimitiveStruct);
            BYTE flags=0;const Node* address=nullptr;Node node={};
            if(!Read(piece,offsetof(PrimitiveStruct,Flags),flags))return false;if(!(flags&1))continue;
#else
            const BYTE* piece=static_cast<const BYTE*>(object)+0x22+p*0x36;BYTE flags=0;const Node* address=nullptr;Node node={};
            if(!Read(piece,0x28,flags))return false;if(!(flags&1))continue;
#endif
            if(!Read(piece,0,address) || !Read(address,0,node) || node.vertexCount<0 || node.vertexCount>16384 || node.faceCount<0 || node.faceCount>8192)return false;
            if(!(flags&2))continue;if(node.vertexCount>2000)return false;
            for(int f=node.selection!=-1?1:0;f<node.faceCount;++f)
            {
                Face face={};if(!Read(node.faces,f*sizeof(Face),face) || face.count<0 || face.count>25)return false;
                for(int i=0;i<face.count;++i){WORD index=0;if(!Read(face.indices,i*2,index) || index>=node.vertexCount)return false;}
            }
        }
        return true;
    }
    std::shared_ptr<const GpuModels::Mesh> PreviewMesh(const std::vector<std::vector<PreviewVertex>>& faces)
    {
        auto mesh=std::make_shared<GpuModels::Mesh>();mesh->skeleton.joints.resize(1);mesh->pieceRadius.resize(1,0);
        mesh->atlasWidth=mesh->atlasHeight=1;mesh->atlas.push_back(0);
        for(const auto& polygon:faces)
        {
            if(polygon.size()>32)return nullptr;
            std::vector<UnitPose::Vec3> positions;
            for(const auto& point:polygon)positions.push_back(point.position);
            std::vector<unsigned> order;if(!Triangulate(positions,order))return nullptr;
            for(size_t at=0;at<order.size();++at)
            {
                // Preview output uses key 0. Keep its prepass material non-key:
                // lookup rejects transparency before the construction wire tint.
                GpuModels::Vertex vertex;vertex.position=polygon[order[at]].position;vertex.u=polygon[order[at]].sweepDepth;vertex.normal={0,1,0};vertex.index=1;vertex.bary[at%3]=1;
                for(unsigned edge=0;edge<3;++edge)
                {
                    unsigned a=order[at-at%3+(edge+1)%3],b=order[at-at%3+(edge+2)%3];
                    vertex.boundary[edge]=((a+1)%polygon.size()==b || (b+1)%polygon.size()==a)?1.f:0.f;
                }
                mesh->vertices.push_back(vertex);if(mesh->vertices.size()>262144)return nullptr;
            }
        }
        return mesh->vertices.empty()?nullptr:mesh;
    }
    bool Preview(const std::shared_ptr<const GpuModels::Mesh>& mesh,unsigned tick,int fill,BYTE edge,unsigned sweep,BYTE sweepColour,HardwareFrameBridge::Unit& output)
    {
        if(!mesh)return false;
        auto instance=std::make_shared<GpuModels::Instance>();instance->mesh=mesh;instance->smooth=false;instance->current.tick=tick;instance->current.pieces.resize(1);
        instance->constructing=true;
        instance->wireIndex=edge;
        // Construction thresholds are nonnegative. Negative thresholds use
        // the preview vertices' pre-rotation depth instead of local height.
        if(sweep)instance->nanoThreshold=-static_cast<float>(sweep);
        instance->nanoColors={{static_cast<float>(fill),sweep?static_cast<float>(sweepColour):static_cast<float>(fill),static_cast<float>(fill)}};
        const BYTE* main=nullptr;
#ifdef TADR_MODEL_TEST
        main=testRoot;
#endif
        if(!ReadActivePalette(main,output.palette))return false;
        output.skinned=instance;output.stockSurfaces=false;output.rasterScale=ModelOptions::Scale();output.rasterScaleY=ModelOptions::ScaleY();output.key=0;return GpuModels::Valid(*instance);
    }
    bool CaptureEffect(const void* source,const std::array<WORD,3>& angles,HardwareFrameBridge::Unit& output,
        const std::shared_ptr<const VisualMotion::Track>& motion,BYTE playerColor,
        const std::shared_ptr<const UnitPose::Sample>& previousPose,
        uint32_t currentTick,int64_t currentTickStart,uint64_t poseIdentityArg,
        bool useTeamColor)
    {
        SnapshotTimer snapshotTimer(1);
        std::lock_guard<std::recursive_mutex> lock(captureMutex);
        if(!inGame || !source || (gameThread && gameThread!=GetCurrentThreadId()))return false;
        Node node;if(!Copy(source,&node,sizeof(node)))return false;
        // 46BAE0 / 4211D0 draws just this node's local vertices. Offsets and descendants
        // are not part of that call; separate engine calls select other pieces.
        node.child=node.sibling=nullptr;node.offset[0]=node.offset[1]=node.offset[2]=0;
#ifndef TADR_MODEL_TEST
        constexpr size_t kObjSize=sizeof(Object3doStruct),kPrimSize=sizeof(PrimitiveStruct);
        constexpr size_t kBaseObjOff=offsetof(Object3doStruct,BaseObject),kPrimFlagsOff=offsetof(PrimitiveStruct,Flags);
#else
        constexpr size_t kObjSize=0x22,kPrimSize=0x36,kBaseObjOff=0x1E,kPrimFlagsOff=0x28;
#endif
        BYTE state[kObjSize+kPrimSize]={};const BYTE* base=state+kObjSize;memcpy(state+kBaseObjOff,&base,4);state[kObjSize+kPrimFlagsOff]=1;
        WorkspaceLease lease(16);auto& workspace=lease.value;auto& addresses=workspace.addresses;addresses.push_back(&node);auto& stamp=workspace.stamp;uint64_t poseIdentity=0;
        const BYTE cacheColor=useTeamColor?playerColor:0xFF;
        bool shared=!useTeamColor && (playerColor==0) && SharedEffects() && SolidEffectStamp(node,stamp);
        if(shared){workspace.nodes.assign(1,node);++captureProfile.sharedEffectRequests;captureProfile.sharedEffectBytes+=stamp.size();}
        bool stable=!shared && SharedEffects() && node.vertexCount>0 && node.vertexCount<=64 && node.faceCount>0 && node.faceCount<=64;
        if(!shared){stamp.clear();if(!SnapshotPieces(state,1,workspace) || !CurrentStamp(state,addresses,playerColor,stamp,poseIdentity,useTeamColor,workspace,stable?static_cast<const Node*>(source):nullptr,nullptr,false))return false;if(stable && !SmallEffectGeometry(node,stamp))return false;}
        if(stable)++captureProfile.stableEffectRequests;
        uintptr_t root=shared?static_cast<uintptr_t>(AssetHash(AssetGroup(0,cacheColor,true),stamp)):reinterpret_cast<uintptr_t>(source);
        const Asset* found=FindAsset(AssetGroup(root,cacheColor,true),stamp);if(shared && found)++captureProfile.sharedEffectHits;if(stable && found)++captureProfile.stableEffectHits;
        if(!found)
        {
            Asset asset;if(!Build(state,addresses,playerColor,asset,useTeamColor,workspace,false) || asset.mesh->vertices.empty())return false;
            asset.root=root;asset.color=cacheColor;asset.effect=true;asset.stamp=std::move(stamp);asset.poseIdentity=poseIdentity;
            found=RememberAsset(std::move(asset));if(!found)return false;
        }
        auto instance=std::make_shared<GpuModels::Instance>();instance->mesh=found->mesh;instance->smooth=false;instance->current.pieces.resize(1);
        // RotateByAngles(4B6CC0): XY, YZ, XZ pairs = Z, X, Y axes.
        instance->current.body={angles[2],angles[1],angles[0]};
        if(ModelOptions::Smooth() && previousPose && currentTickStart>0)
        {
            instance->current.identity=poseIdentityArg;
            instance->current.model=reinterpret_cast<uintptr_t>(source);
            instance->current.epoch=1;
            instance->current.tick=currentTick;
            instance->current.tickStart=currentTickStart;
            instance->previous=previousPose;
            instance->smooth=true;
        }
        instance->motion=motion;
        HardwareFrameBridge::Unit result;result.skinned=instance;result.stockSurfaces=false;result.key=1;result.rasterScale=ModelOptions::Scale();result.rasterScaleY=ModelOptions::ScaleY();
        if(!Canvas(*instance,result.width,result.height,result.hotX,result.hotY))return false;
        const BYTE* main=nullptr;
#ifdef TADR_MODEL_TEST
        main=testRoot;
#endif
#ifndef TADR_MODEL_TEST
        if(!framePaletteValid)
        {
            if(!ReadActivePalette(main,cachedFramePalette))return false;
            framePaletteValid=true;
        }
        memcpy(result.palette,cachedFramePalette,sizeof(result.palette));
#else
        if(!ReadActivePalette(main,result.palette))return false;
#endif
        output=std::move(result);return GpuModels::Valid(*output.skinned);
    }
    void ObserveTick()
    {
        std::lock_guard<std::recursive_mutex> lock(captureMutex);
        if(!inGame)return;const BYTE* main=nullptr;uint32_t tick=0;
#ifndef TADR_MODEL_TEST
        if(!Read(TAmainStruct_PtrPtr,0,main) || !Read(main,offsetof(TAdynmemStruct,GameTime),tick))return;
#else
        if(!Read(reinterpret_cast<const void*>(0x511DE8),0,main) || !Read(main,0x38A47,tick))return;
#endif
        if(!tickStart || tick!=seenTick){LARGE_INTEGER now;QueryPerformanceCounter(&now);seenTick=tick;tickStart=now.QuadPart;}
    }
    void GameState(bool active)
    {
        std::lock_guard<std::recursive_mutex> lock(captureMutex);
        if(!active && inGame){ClearAssets();for(auto& workspace:captureWorkspaces)workspace=CaptureWorkspace();history.clear();cloakBlend.reset();cloakBlendIdentity=nullptr;lightTable.reset();lightTableIdentity=nullptr;modelShadeTable.reset();++epoch;tickStart=0;gameThread=0;
#ifndef TADR_MODEL_TEST
        framePaletteValid=false;
        frameBlendTableValid=false;
        frameShadeTableValid=false;
        frameShadeTableSource=nullptr;
#endif
        }
        inGame=active;
    }
    void ForgetPoseHistory(const void* object)
    {
        if(!object)return;
        std::lock_guard<std::recursive_mutex> lock(captureMutex);
        history.erase(object);
    }
#ifdef TADR_MODEL_TEST
    uint64_t testTableRequests=0;
    uint64_t TableRequestsForTest(){return testTableRequests;}
#endif
    std::shared_ptr<const std::vector<BYTE>> BlendTable()
    {
#ifdef TADR_MODEL_TEST
        ++testTableRequests;
#endif
        std::lock_guard<std::recursive_mutex> lock(captureMutex);
        if(!inGame || (gameThread && gameThread!=GetCurrentThreadId()))return nullptr;
#ifndef TADR_MODEL_TEST
        if(frameBlendTableValid && cloakBlend)return cloakBlend;
#endif
#ifdef TADR_MODEL_TEST
        if(testRoot)
        {
            if(!cloakBlend){auto owned=std::make_shared<std::vector<BYTE>>(65536);for(unsigned source=0;source<256;++source)for(unsigned target=0;target<256;++target)(*owned)[source*256+target]=static_cast<BYTE>((source+target)/2);cloakBlend=owned;}
            return cloakBlend;
        }
#endif
        const BYTE* program=nullptr;const void* current=nullptr;
#ifndef TADR_MODEL_TEST
        if(!Read(TAProgramStruct_PtrPtr,0,program) || !Read(program,offsetof(TAProgramStruct,ALPHA_TABLE),current) || !current)return nullptr;
#else
        if(!Read(reinterpret_cast<const void*>(0x51FBD0),0,program) || !Read(program,0xC0,current) || !current)return nullptr;
#endif
        if(!cloakBlend || current!=cloakBlendIdentity){auto owned=std::make_shared<std::vector<BYTE>>(65536);if(!Copy(current,owned->data(),owned->size()))return nullptr;cloakBlend=owned;cloakBlendIdentity=current;}
#ifndef TADR_MODEL_TEST
        frameBlendTableValid=true;
#endif
        return cloakBlend;
    }
    bool CopyLightRow(unsigned row,std::array<BYTE,256>& output)
    {
        std::lock_guard<std::recursive_mutex> lock(captureMutex);
        if(!inGame || row>=32 || (gameThread && gameThread!=GetCurrentThreadId()))return false;
        const BYTE* program=nullptr;const BYTE* current=nullptr;
#ifndef TADR_MODEL_TEST
        return Read(TAProgramStruct_PtrPtr,0,program) && Read(program,offsetof(TAProgramStruct,LIGHT_TABLE),current) && current && Copy(current+row*256,output.data(),output.size());
#else
        return Read(reinterpret_cast<const void*>(0x51FBD0),0,program) && Read(program,0xC8,current) && current && Copy(current+row*256,output.data(),output.size());
#endif
    }
    std::shared_ptr<const std::vector<BYTE>> LightTable()
    {
#ifdef TADR_MODEL_TEST
        ++testTableRequests;
#endif
        std::lock_guard<std::recursive_mutex> lock(captureMutex);
        if(!inGame || (gameThread && gameThread!=GetCurrentThreadId()))return nullptr;
        const BYTE* program=nullptr;const void* current=nullptr;
#ifndef TADR_MODEL_TEST
        if(!Read(TAProgramStruct_PtrPtr,0,program) || !Read(program,offsetof(TAProgramStruct,LIGHT_TABLE),current) || !current)return nullptr;
#else
        if(!Read(reinterpret_cast<const void*>(0x51FBD0),0,program) || !Read(program,0xC8,current) || !current)return nullptr;
#endif
        if(!lightTable || current!=lightTableIdentity){auto owned=std::make_shared<std::vector<BYTE>>(8192);if(!Copy(current,owned->data(),owned->size()))return nullptr;lightTable=owned;lightTableIdentity=current;}
        return lightTable;
    }
#ifndef TADR_MODEL_TEST
    struct LiveUnitHeader
    {
        const BYTE *unit,*definition,*main,*player,*cargo,*basePtr,*featureUnit;
        WORD count,id,cloak,renderFlags;
        BYTE owner,color,sea,local;
        DWORD defFlags,flags,tick;
        float remaining;
        std::array<WORD,3> body;
        std::array<int,3> position;
        UnitPose::Vec3 sun;
        float shadeScale;
    };
    bool ReadLiveUnitHeader(const BYTE* object,LiveUnitHeader& out)
    {
        __try
        {
            if(!object)return false;
            const auto* obj=reinterpret_cast<const Object3doStruct*>(object);
            out.count=static_cast<WORD>(obj->NumParts);
            if(!out.count || out.count>256)return false;
            const UnitStruct* u=obj->ThisUnit;
            if(!u)return false;
            out.unit=reinterpret_cast<const BYTE*>(u);
            const UnitDefStruct* def=u->UnitType;
            if(!def)return false;
            out.definition=reinterpret_cast<const BYTE*>(def);
            out.owner=u->cOwnerID;
            if(out.owner>=10)return false;
            out.id=static_cast<WORD>(u->UnitInGameIndex);
            out.remaining=u->Nanoframe;
            if(!std::isfinite(out.remaining) || out.remaining<0 || out.remaining>1)return false;
            out.defFlags=static_cast<DWORD>(def->UnitTypeMask_0);
            out.cargo=reinterpret_cast<const BYTE*>(u->FirstTransportedUnit_p);
            out.cloak=u->cIsCloaked;
            const TAdynmemStruct* ta=*TAmainStruct_PtrPtr;
            if(!ta)return false;
            out.main=reinterpret_cast<const BYTE*>(ta);
            const PlayerInfoStruct* pi=ta->Players[out.owner].PlayerInfo;
            if(!pi)return false;
            out.player=reinterpret_cast<const BYTE*>(pi);
            out.color=static_cast<BYTE>(pi->PlayerLogoColor);
            out.basePtr=reinterpret_cast<const BYTE*>(obj->BaseObject);
            out.tick=static_cast<DWORD>(ta->GameTime);
            out.body={obj->ModelTurn.X,obj->ModelTurn.Y,obj->ModelTurn.Z};
            out.flags=u->UnitSelected;
            out.renderFlags=static_cast<WORD>(static_cast<BYTE>(ta->GameOptionMask));
            memcpy(&out.sun,reinterpret_cast<const void*>(0x5065F8),sizeof(out.sun));
            memcpy(&out.shadeScale,reinterpret_cast<const void*>(0x4FD4CC),sizeof(out.shadeScale));
            out.sea=ta->SeaLevel;
            out.local=static_cast<BYTE>(ta->LOS_Sight_PlayerID);
            out.featureUnit=reinterpret_cast<const BYTE*>(static_cast<uintptr_t>(ta->Feature_Unit));
            memcpy(out.position.data(),&u->XPos__,sizeof(out.position));
            return true;
        }
        __except(EXCEPTION_EXECUTE_HANDLER){return false;}
    }
#endif
    bool Capture(const BYTE* object,unsigned width,unsigned height,int hotX,int hotY,BYTE key,bool hasHeight,HardwareFrameBridge::Unit& output)
    {
        SnapshotTimer snapshotTimer(0,capturePath.empty());
        std::lock_guard<std::recursive_mutex> lock(captureMutex);
        refusal="not in game or wrong capture thread";
        if(!inGame || !object)return false;if(!gameThread)gameThread=GetCurrentThreadId();if(gameThread!=GetCurrentThreadId())return false;
        refusal="cyclic or oversized factory child graph";
        if(capturePath.size()>=16 || std::find(capturePath.begin(),capturePath.end(),object)!=capturePath.end())return false;
        CapturePath path(object);
        refusal="unit header, owner, construction state or definition";
        const BYTE *unit=nullptr,*definition=nullptr,*main=nullptr,*player=nullptr,*cargo=nullptr,*featureUnit=nullptr;
        WORD count=0,id=0,cloak=0,renderFlags=0;BYTE owner=0,color=0,sea=0,local=0;DWORD defFlags=0,flags=0,tick=0;float remaining=0,rawRemaining=0;
        std::array<WORD,3> body={};std::array<int,3> position={};
#ifndef TADR_MODEL_TEST
        LiveUnitHeader hdr={};
        if(!ReadLiveUnitHeader(object,hdr))return false;
        unit=hdr.unit;definition=hdr.definition;main=hdr.main;player=hdr.player;cargo=hdr.cargo;featureUnit=hdr.featureUnit;
        count=hdr.count;id=hdr.id;cloak=hdr.cloak;renderFlags=hdr.renderFlags;
        owner=hdr.owner;color=hdr.color;sea=hdr.sea;local=hdr.local;
        defFlags=hdr.defFlags;flags=hdr.flags;tick=hdr.tick;remaining=hdr.remaining;rawRemaining=hdr.remaining;
        const BYTE* canonicalObject=object;
        const BYTE* canonicalUnit=unit;
#if TRANSPORT_ANIMATIONS_ENABLE
        const void* mapped=TransportAnimations::CanonicalObject(object);
        if(mapped && mapped!=object)
        {
            canonicalObject=static_cast<const BYTE*>(mapped);
            const BYTE* realOwner=nullptr;
            if(Read(canonicalObject,offsetof(Object3doStruct,ThisUnit),realOwner) && realOwner)
                canonicalUnit=realOwner;
        }
#endif
#if REPAIR_HEALTH_SYNC_ENABLE
        remaining=RepairHealthSync::DisplayNanoframe(reinterpret_cast<const UnitStruct*>(canonicalUnit));
#endif
        // Recorder's NanoFrameUnits plugin splices 0x458E18 after DllMain to give
        // placement ghosts (unit index 0xFFFE/0xFFFF) fixed non-shimmering colours.
        static const BYTE kStockNanoSlotLoad[7]={0x66,0x8B,0x8A,0xA8,0x00,0x00,0x00};
        if((id==0xFFFEu || id==0xFFFFu) && remaining>0.f &&
            memcmp(reinterpret_cast<const void*>(0x00458E18u),kStockNanoSlotLoad,sizeof(kStockNanoSlotLoad))!=0)
        {
            refusal="recorder build-spot nanoframe hook at 0x458E18";
            return false;
        }
        body=hdr.body;position=hdr.position;
#else
        if(!Read(object,0,count) || !count || count>256 || !Read(object,0xC,unit) || !Read(unit,0x92,definition) || !Read(unit,0xFF,owner) || owner>=10 || !Read(unit,0xA8,id) || !Read(unit,0x104,remaining) || !std::isfinite(remaining) || remaining<0 || remaining>1 || !Read(definition,0x241,defFlags))return false;
        rawRemaining=remaining;
        refusal="cargo or cloak state";
        if(!Read(unit,0x8A,cargo) || !Read(unit,0x10E,cloak))return false;
        main=testRoot;
        refusal="root or player palette";
        if((!main && !Read(reinterpret_cast<const void*>(0x511DE8),0,main)) || !Read(main,0x1B8A+owner*0x14B,player) || !Read(player,0x96,color))return false;
        if(!Read(main,0x1420F,featureUnit))featureUnit=nullptr;
        const BYTE* canonicalObject=object;
        const BYTE* canonicalUnit=unit;
#endif
        WorkspaceLease lease(static_cast<unsigned>(capturePath.size()-1));auto& workspace=lease.value;auto& addresses=workspace.addresses;addresses.resize(count);
        refusal="piece node table";if(!SnapshotPieces(object,count,workspace))return false;
#ifndef TADR_MODEL_TEST
        std::array<uint64_t,4> cachedMask={};
#endif
#ifndef TADR_MODEL_TEST
        constexpr size_t kPiecesOff=sizeof(Object3doStruct);
        constexpr size_t kPieceStride=sizeof(PrimitiveStruct);
        constexpr size_t kPieceMoveOff=offsetof(PrimitiveStruct,XPos);
        constexpr size_t kPieceTurnOff=offsetof(PrimitiveStruct,XTurn);
        constexpr size_t kPieceFlagsOff=offsetof(PrimitiveStruct,Flags);
#else
        constexpr size_t kPiecesOff=0x22,kPieceStride=0x36,kPieceMoveOff=4,kPieceTurnOff=0x10,kPieceFlagsOff=0x28;
#endif
        for(unsigned p=0;p<count;++p)
        {
            if(workspace.pieces.empty()){if(!Read(object,kPiecesOff+p*kPieceStride,addresses[p]))return false;}
            else
            {
                const BYTE* pieceData=workspace.pieces.data()+p*kPieceStride;
                memcpy(&addresses[p],pieceData,sizeof(addresses[p]));
#ifndef TADR_MODEL_TEST
                if(pieceData[kPieceFlagsOff]&2)cachedMask[p>>6]|=(1ull<<(p&63));
#endif
            }
            if(!addresses[p])return false;
        }
        uintptr_t assetRoot=reinterpret_cast<uintptr_t>(addresses[0]);uint64_t poseIdentity=0;
        const Asset* found=nullptr;
#ifndef TADR_MODEL_TEST
        bool fastBaseValid=false;unsigned fastBase=0;uint64_t fastKey=0;
        if(!workspace.pieces.empty())
        {
            const uintptr_t startAddr=reinterpret_cast<uintptr_t>(object)+kPiecesOff;
            const uintptr_t baseAddr=reinterpret_cast<uintptr_t>(hdr.basePtr);
            if(baseAddr>=startAddr && (baseAddr-startAddr)%kPieceStride==0 && (baseAddr-startAddr)/kPieceStride<count)
            {
                fastBase=static_cast<unsigned>((baseAddr-startAddr)/kPieceStride);
                fastBaseValid=true;
                fastKey=FastUnitKey(assetRoot,color,count,fastBase,cachedMask);
                auto fastIt=fastUnitAssets.find(fastKey);
                if(fastIt!=fastUnitAssets.end() && fastIt->second.root==assetRoot && fastIt->second.color==color &&
                    fastIt->second.count==count && fastIt->second.base==fastBase && fastIt->second.cachedMask==cachedMask &&
                    (!fastIt->second.animCount || VerifyFastAnimFaces(fastIt->second.animFaces,fastIt->second.animCount,color)))
                {
                    TouchFastAsset(fastIt->second.cached);
                    found=&fastIt->second.cached->value;
                    poseIdentity=fastIt->second.poseIdentity;
                }
            }
        }
        if(!found)
        {
            FastAnimCollector animCollector;
            auto& stamp=workspace.stamp;refusal="current model graph stamp";
            if(!CurrentStamp(object,addresses,color,stamp,poseIdentity,true,workspace,nullptr,&animCollector))return false;
            CachedAsset* foundCached=FindAssetCached(AssetGroup(assetRoot,color,false),stamp);
            if(!foundCached)
            {
                refusal="static mesh topology, polygon or material layout";
                Asset a;if(!Build(object,addresses,color,a,true,workspace))return false;
                a.stamp=std::move(stamp);a.root=assetRoot;a.color=color;a.poseIdentity=poseIdentity;
                foundCached=RememberAssetCached(std::move(a));if(!foundCached)return false;
            }
            found=&foundCached->value;
            if(!animCollector.overflow && fastBaseValid && (fastUnitAssets.size()<4096 || fastUnitAssets.find(fastKey)!=fastUnitAssets.end()))
            {
                FastUnitEntry entry={assetRoot,color,count,fastBase,cachedMask,foundCached,found->poseIdentity,animCollector.count,{}};
                for(BYTE i=0;i<animCollector.count;++i)entry.animFaces[i]=animCollector.faces[i];
                fastUnitAssets[fastKey]=entry;
            }
        }
#else
        auto& stamp=workspace.stamp;refusal="current model graph stamp";if(!CurrentStamp(object,addresses,color,stamp,poseIdentity,true,workspace))return false;
        found=FindAsset(AssetGroup(assetRoot,color,false),stamp);
        if(!found)
        {
            refusal="static mesh topology, polygon or material layout";
            Asset a;if(!Build(object,addresses,color,a,true,workspace))return false;
            a.stamp=std::move(stamp);a.root=assetRoot;a.color=color;a.poseIdentity=poseIdentity;
            found=RememberAsset(std::move(a));if(!found)return false;
        }
#endif
        refusal="tick or raw pose fields";const Asset& asset=*found;
        auto instance=std::make_shared<GpuModels::Instance>();
        instance->mesh=asset.mesh;instance->zeroShade=static_cast<float>(zeroShade);instance->smooth=ModelOptions::Smooth();
        if(!asset.mesh->animatedFaces.empty())
        {
            instance->animVertices=asset.mesh->animTemplates;
            uint16_t cachedPiece=0xFFFFu;
            const void* cachedFacesPtr=nullptr;
            int cachedFaceCount=0;
            for(const auto& af:asset.mesh->animatedFaces)
            {
                if(af.pieceIndex>=addresses.size()){refusal="animated face piece index";return false;}
                if(af.pieceIndex!=cachedPiece)
                {
                    cachedPiece=af.pieceIndex;
                    cachedFacesPtr=nullptr;
                    cachedFaceCount=0;
                    if(!Read(addresses[cachedPiece],offsetof(Node,faceCount),cachedFaceCount) ||
                        !Read(addresses[cachedPiece],offsetof(Node,faces),cachedFacesPtr))
                    {refusal="animated face node read";return false;}
                }
                if(cachedFaceCount<=0 || af.faceIndex>=static_cast<unsigned>(cachedFaceCount) || !cachedFacesPtr){refusal="animated face index";return false;}
                WORD stateA=0;
                if(!Read(static_cast<const Face*>(cachedFacesPtr)+af.faceIndex,offsetof(Face,stateA),stateA))
                {refusal="animated face state";return false;}
                const auto& rect=af.frames[stateA%af.frames.size()];
                for(uint32_t k=0;k<af.templateCount;++k)
                {
                    auto& v=instance->animVertices[af.templateStart+k];
                    v.rx=rect.rx;v.ry=rect.ry;v.rw=rect.rw;v.rh=rect.rh;
                }
            }
        }
        UnitPose::Sample& sample=instance->current;
        const bool isFeature=(featureUnit && canonicalUnit==featureUnit);
        sample.identity=isFeature?((0xFFFF0000ull<<32)|reinterpret_cast<uintptr_t>(canonicalObject)):((static_cast<uint64_t>(id)<<32)|reinterpret_cast<uintptr_t>(canonicalUnit));
        sample.model=asset.poseIdentity;sample.epoch=epoch;
#ifndef TADR_MODEL_TEST
        sample.tick=tick;
#else
        if(!Read(main,0x38A47,sample.tick))return false;
#endif
        if(!tickStart || sample.tick!=seenTick){LARGE_INTEGER now;QueryPerformanceCounter(&now);seenTick=sample.tick;tickStart=now.QuadPart;}sample.tickStart=tickStart;
#ifdef TADR_MODEL_TEST
        if(!Read(object,0x18,body))return false;
#endif
        sample.body={body[2],body[1],body[0]};sample.pieces.resize(count);
        for(unsigned p=0;p<count;++p)
        {
            const BYTE* primitive=object+kPiecesOff+p*kPieceStride;auto& fields=sample.pieces[p];
            if(workspace.pieces.empty()){if(!Read(primitive,kPieceMoveOff,fields.move) || !Read(primitive,kPieceTurnOff,fields.turn) || !Read(primitive,kPieceFlagsOff,fields.flags))return false;}
            else{const BYTE* source=workspace.pieces.data()+p*kPieceStride;memcpy(&fields.move,source+kPieceMoveOff,sizeof(fields.move));memcpy(&fields.turn,source+kPieceTurnOff,sizeof(fields.turn));fields.flags=source[kPieceFlagsOff];}
        }
        if(capturePath.size()==1 && history.size()>=4096)history.clear();History& prior=history[canonicalObject];
        if(prior.current.identity!=sample.identity || prior.current.model!=sample.model || prior.current.epoch!=sample.epoch || (prior.finished && rawRemaining>0.f))prior.previous.reset();
        else if(prior.current.tick!=sample.tick)prior.previous=std::make_shared<const UnitPose::Sample>(prior.current);
        instance->previous=prior.previous;
        refusal="lighting or palette data";
        const BYTE *program=nullptr,*table=nullptr;
#ifdef TADR_MODEL_TEST
        if(!Read(unit,0x110,flags) || !Read(main,0x37F06,renderFlags))return false;
#endif
        if(hasHeight)
        {
            GpuModels::Construction(*instance,remaining,id,sample.tick);
            // Retail 0x459610..0x459641: for root non-structure units
            // (!(unit+0x110 & 0x20000000)), TA unconditionally re-runs
            // 0x459830(mode=0) after 0x458DD0, and 0x459974 bypasses the mode
            // filter whenever Nanoframe!=0, filling every visible piece with
            // its textures while leaving the flashing wireframe edges.
            // Structures (0x20000000) skip 0x459641 and factory cargo
            // (capturePath.size()>1) uses 0x459670..0x459686 without it, so
            // both keep the full 5-stage wireframe-to-texture progression.
            // Escalation and the recorder's Builders plugin patch 0x45961B
            // from 0x13 to 0x00 so mobile units also use the 5-stage colours.
#ifndef TADR_MODEL_TEST
            const bool retailMobileFill=(*reinterpret_cast<const BYTE*>(0x0045961Au)!=0x74u) ||
                (*reinterpret_cast<const BYTE*>(0x0045961Bu)!=0x00u);
#else
            const bool retailMobileFill=true;
#endif
            if(instance->constructing && retailMobileFill && capturePath.size()==1 && !(flags&0x20000000))
                instance->nanoColors={{-1.f,-1.f,-1.f}};
        }
#ifndef TADR_MODEL_TEST
        if(instance->constructing)
        {
            for(float& index:instance->nanoColors)if(index>=0)index=TeamColorNanolathe::MapNanoframeColor(color,static_cast<BYTE>(index));
            instance->wireIndex=TeamColorNanolathe::MapNanoframeColor(color,static_cast<BYTE>(instance->wireIndex));
        }
#endif
        instance->lit=(flags&0x20000000) && (renderFlags&0x20) && std::any_of(sample.pieces.begin(),sample.pieces.end(),[](const UnitPose::Fields& p){return (p.flags&7)==7;});
#ifdef TADR_MODEL_TEST
        if(testRoot){instance->sun={0,1,0};instance->shadeScale=5;}
        else if(!Read(reinterpret_cast<const void*>(0x5065F8),0,instance->sun) || !Read(reinterpret_cast<const void*>(0x4FD4CC),0,instance->shadeScale))return false;
#else
        instance->sun=hdr.sun;instance->shadeScale=hdr.shadeScale;
#endif
        HardwareFrameBridge::Unit result;result.identityToken=reinterpret_cast<uintptr_t>(canonicalObject);result.skinned=instance;result.width=width;result.height=height;result.hotX=hotX;result.hotY=hotY;result.key=key;result.hasHeight=hasHeight;result.heightBias=(defFlags&0x40000000)?125.f:50.f;result.stockSurfaces=false;
        result.sourceWidth=width;result.sourceHeight=height;result.sourceHotX=hotX;result.sourceHotY=hotY;result.rasterScale=ModelOptions::Scale();result.rasterScaleY=ModelOptions::ScaleY();
        refusal="interpolated model exceeds bounded canvas";if(!Canvas(*instance,result.width,result.height,result.hotX,result.hotY))return false;
#ifndef TADR_MODEL_TEST
        if(!framePaletteValid)
        {
            if(!ReadActivePalette(main,cachedFramePalette))return false;
            framePaletteValid=true;
        }
        memcpy(result.palette,cachedFramePalette,sizeof(result.palette));
#else
        if(!ReadActivePalette(main,result.palette))return false;
#endif
        // Retail 0x459200 composites attached children into the root's
        // CompositeBuffer without checking child cIsCloaked&4, then blits the
        // group once using only the root's cIsCloaked&4 flag.
        if((cloak&4) && capturePath.size()==1)
        {
            refusal="cloak palette blend table";
            result.opacity=.5f;result.blend=BlendTable();if(!result.blend)return false;
        }
        if(instance->lit)
        {
#ifndef TADR_MODEL_TEST
            if(!Read(TAProgramStruct_PtrPtr,0,program) || !Read(program,offsetof(TAProgramStruct,SHADE_TABLE),table))return false;
#else
            if(!Read(reinterpret_cast<const void*>(0x51FBD0),0,program) || !Read(program,0xC4,table))return false;
#endif
            result.shade=SnapshotShadeTable(table);
            if(!result.shade)return false;
        }
        refusal="waterline policy or palette remap";
#ifdef TADR_MODEL_TEST
        if(!Read(main,0x1427F,sea) || !Read(main,0x2A43,local) || !Read(unit,0x6A,position))return false;
#endif
        int altitude=static_cast<SHORT>(static_cast<unsigned>(position[1])>>16),sub=sea-altitude;
        if(hasHeight)
        {
            if(defFlags&0x40000000)instance->digCut=125;
            if(sub>0)
            {
                instance->waterCut=static_cast<BYTE>(sub+static_cast<int>(result.heightBias));instance->waterMode=owner!=local && !(flags&0x200)?1:2;
                if(instance->waterMode==2)
                {
                    instance->water.resize(256);
#ifdef TADR_MODEL_TEST
                    if(testRoot){for(unsigned i=0;i<256;++i)instance->water[i]=static_cast<BYTE>(i);}
                    else
                    if((!program && !Read(reinterpret_cast<const void*>(0x51FBD0),0,program)) || !Read(program,0xD0,table) || !Copy(table,instance->water.data(),256))return false;
#else
                    if((!program && !Read(TAProgramStruct_PtrPtr,0,program)) || !Read(program,offsetof(TAProgramStruct,BLUE_TABLE),table) || !Copy(table,instance->water.data(),256))return false;
#endif
                }
            }
        }
        std::vector<const BYTE*> children;
#if !defined(TADR_MODEL_TEST) && FACTORY_EXIT_DEPTH_ENABLE
        auto computeMinPosedLocalY=[](const GpuModels::Instance& inst)->float
        {
            if(!inst.mesh || inst.mesh->vertices.empty())return 0.f;
            UnitPose::Result posed;
            if(!UnitPose::Compose(inst.mesh->skeleton,inst.current,nullptr,0,0,false,posed))return 0.f;
            float minY=1e30f;
            for(const auto& v:inst.mesh->vertices)
            {
                const size_t piece=static_cast<size_t>(v.piece+.5f);
                if(piece>=posed.matrices.size() || !(posed.flags[piece]&1))continue;
                const UnitPose::Vec3 p=UnitPose::Transform(posed.matrices[piece],v.position);
                if(p.y<minY)minY=p.y;
            }
            return minY<1e29f?minY:0.f;
        };
        std::vector<HardwareFrameBridge::Unit::Attached> pendingExitShadows;
#endif
        while(cargo)
        {
            refusal="cyclic or oversized factory cargo list";
            if(children.size()>=64 || std::find(children.begin(),children.end(),cargo)!=children.end() || cargo==unit)return false;
            children.push_back(cargo);const BYTE* next=nullptr;DWORD state=0;
#ifndef TADR_MODEL_TEST
            if(!Read(cargo,offsetof(UnitStruct,pNextUnitInSortBucket),next) || !Read(cargo,offsetof(UnitStruct,UnitSelected),state))return false;
#else
            if(!Read(cargo,0x8E,next) || !Read(cargo,0x110,state))return false;
#endif
            if(!(state&0x20000))
            {
                if(result.attached.size()>=16)return false;
                const BYTE* childObject=nullptr;std::array<int,3> childPosition={};
#ifndef TADR_MODEL_TEST
                if(!Read(cargo,offsetof(UnitStruct,Object3do),childObject) || !Read(cargo,offsetof(UnitStruct,XPos__),childPosition))return false;
#else
                if(!Read(cargo,0x9E,childObject) || !Read(cargo,0x6A,childPosition))return false;
#endif
                HardwareFrameBridge::Unit child;
                if(!Capture(childObject,1,1,0,0,key,true,child))return false;
                bool isExitChild=false;
#if !defined(TADR_MODEL_TEST) && FACTORY_EXIT_DEPTH_ENABLE
                isExitChild=FactoryExitDepth::IsAttachedExitChild(reinterpret_cast<const UnitStruct*>(cargo));
#endif
                // Retail 0x459200 runs one waterline Cut/Tint pass on CompositeBuffer
                // using only the root parent's altitude, owner, and sonar bit (0x200).
                // Unfinished attached cargo (e.g. a submarine building in a shipyard)
                // does not carry its own sonar bit, so computing waterMode from the
                // child erases enemy/replay underwater builds even with full sonar.
                // Temporary FactoryExitDepth exit children keep their own waterline
                // policy to match ChildCompositeDrawProc.
                if(!isExitChild && child.skinned)
                {
                    int desiredMode=0;
                    float desiredCut=-1.f;
                    if(instance->waterMode!=0)
                    {
                        int childAltitude=static_cast<SHORT>(static_cast<unsigned>(childPosition[1])>>16);
                        int childCut=(sea-childAltitude)+static_cast<int>(result.heightBias);
                        if(childCut>=0)
                        {
                            desiredMode=instance->waterMode;
                            desiredCut=static_cast<float>((std::min)(childCut,255));
                        }
                    }
                    if(child.skinned->waterMode!=desiredMode || child.skinned->waterCut!=desiredCut ||
                        (desiredMode==2 && child.skinned->water!=instance->water))
                    {
                        auto adjusted=std::make_shared<GpuModels::Instance>(*child.skinned);
                        adjusted->waterMode=desiredMode;
                        adjusted->waterCut=desiredCut;
                        adjusted->water=(desiredMode==2)?instance->water:std::vector<BYTE>();
                        child.skinned=adjusted;
                    }
                }
                auto delta=[&](unsigned axis){return static_cast<float>(floor((static_cast<double>(childPosition[axis])-position[axis])/65536.0));};
                UnitPose::Vec3 offset={delta(0),delta(1),-delta(2)};
                float radius=(std::max)(static_cast<float>(result.hotX),result.hotY/1.118034f);
                float childRadius=(std::max)(static_cast<float>(child.hotX),child.hotY/1.118034f)+sqrtf(Dot(offset,offset));
                radius=(std::max)(radius,childRadius);
                if(radius>900)return false;
#if !defined(TADR_MODEL_TEST) && FACTORY_EXIT_DEPTH_ENABLE
                const UnitStruct* const childUnitPtr=reinterpret_cast<const UnitStruct*>(cargo);
                const UnitStruct* const parentUnitPtr=reinterpret_cast<const UnitStruct*>(unit);
                if(child.skinned && FactoryExitDepth::IsSubmergedExitChild(childUnitPtr))
                {
                    const float minY=computeMinPosedLocalY(*child.skinned);
                    const float targetBaseY=static_cast<float>(sea-altitude)+2.f;
                    const float lift=targetBaseY-(minY+offset.y);
                    if(lift>0.f)
                    {
                        auto adjusted=std::make_shared<GpuModels::Instance>(*child.skinned);
                        adjusted->depthBias=lift;
                        child.skinned=adjusted;
                    }
                }
                else if(child.skinned)
                {
                    int shadowDeltaY=0;
                    if(FactoryExitDepth::ShouldCastHardwareExitShadow(childUnitPtr,parentUnitPtr,shadowDeltaY))
                    {
                        const float minY=computeMinPosedLocalY(*child.skinned);
                        const float bodyLift=3.f-minY;
                        if(bodyLift>0.f)
                        {
                            auto adjusted=std::make_shared<GpuModels::Instance>(*child.skinned);
                            adjusted->depthBias=bodyLift;
                            child.skinned=adjusted;
                        }
                        UnitPose::Vec3 shadowOffset={offset.x+5.f,offset.y,offset.z-static_cast<float>(shadowDeltaY)};
                        const float shadowRadius=(std::max)(static_cast<float>(child.hotX),child.hotY/1.118034f)+sqrtf(Dot(shadowOffset,shadowOffset));
                        if(shadowRadius<=900.f)
                        {
                            radius=(std::max)(radius,shadowRadius);
                            HardwareFrameBridge::Unit shadowChild=child;
                            shadowChild.identityToken=0;
                            shadowChild.attached.clear();
                            auto shadowPose=std::make_shared<GpuModels::Instance>(*child.skinned);
                            shadowPose->shadow=3;
                            shadowPose->lit=false;
                            shadowPose->constructing=false;
                            shadowPose->depthBias=2.5f;
                            if(child.skinned->waterMode!=0 && child.skinned->waterCut>=0.f)
                            {
                                shadowPose->waterMode=1;
                                shadowPose->waterCut=child.skinned->waterCut;
                            }
                            else
                            {
                                shadowPose->waterMode=0;
                                shadowPose->waterCut=-1.f;
                            }
                            shadowPose->digCut=-1.f;
                            shadowPose->water.clear();
                            shadowChild.skinned=shadowPose;
                            pendingExitShadows.push_back({std::make_shared<const HardwareFrameBridge::Unit>(std::move(shadowChild)),shadowOffset});
                        }
                    }
                }
#endif
                result.hotX=static_cast<int>(ceilf(radius))+2;result.hotY=static_cast<int>(ceilf(radius*1.118034f))+2;result.width=result.hotX*2;result.height=result.hotY*2;
                result.attached.push_back({std::make_shared<const HardwareFrameBridge::Unit>(std::move(child)),offset});
            }
            cargo=next;
        }
        // On the non-depth 0x459200 path (hasHeight==false), a cloaked root
        // blits blended while attached child pieces draw opaque via DrawPiece.
        if(!hasHeight && (cloak&4) && capturePath.size()==1 && !result.attached.empty())
        {
            refusal="cloaked non-depth attached group remains software";
            return false;
        }
#if !defined(TADR_MODEL_TEST) && FACTORY_EXIT_DEPTH_ENABLE
        for(auto& exitShadow:pendingExitShadows)
        {
            if(result.attached.size()>=32)break;
            result.attached.push_back(std::move(exitShadow));
        }
#endif
        refusal="owned mesh or pose validation";if(!GpuModels::Valid(*instance))return false;
        prior.current.identity=sample.identity;prior.current.model=sample.model;prior.current.epoch=sample.epoch;
        prior.current.tick=sample.tick;prior.current.tickStart=sample.tickStart;prior.current.body=sample.body;
        prior.current.pieces.assign(sample.pieces.begin(),sample.pieces.end());
        prior.finished=rawRemaining==0.f;
        output=std::move(result);refusal="none";return true;
    }
#ifdef TADR_MODEL_TEST
#include "../../tools/model-asset-audit.inl"
    bool SmokeTest()
    {
        std::vector<BYTE> root(0x38A50),unit(0x300),definition(0x300),player(256),object(0x22+2*0x36);
        auto write=[](std::vector<BYTE>& bytes,size_t at,const void* value,size_t n){memcpy(bytes.data()+at,value,n);};
        const BYTE* pointer=player.data();write(root,0x1B8A,&pointer,4);pointer=definition.data();write(unit,0x92,&pointer,4);
        pointer=unit.data();write(object,0xC,&pointer,4);WORD count=2;write(object,0,&count,2);WORD id=7;write(unit,0xA8,&id,2);
        pointer=object.data()+0x22;write(object,0x1E,&pointer,4);
        int xyz[]={0,0,0, 8*65536,0,0, 0,0,-8*65536, 8*65536,0,-8*65536};WORD indices[]={0,1,2};
        Face faces[2]={};Node nodes[2]={};
        for(unsigned p=0;p<2;++p)
        {
            faces[p].color=p+2;faces[p].count=3;faces[p].indices=indices;faces[p].flags=1;
            nodes[p].vertexCount=3;nodes[p].faceCount=1;nodes[p].selection=-1;nodes[p].vertices=xyz;nodes[p].faces=&faces[p];
            const Node* address=&nodes[p];write(object,0x22+p*0x36,&address,4);object[0x22+p*0x36+0x28]=1;
        }
        nodes[0].child=&nodes[1];nodes[1].offset[0]=4*65536;
        bool shadowSafe=ShadowGeometrySafe(object.data());object[0x22+0x28]=3;nodes[0].vertexCount=2001;
        shadowSafe=shadowSafe && !ShadowGeometrySafe(object.data());nodes[0].vertexCount=3;faces[0].count=26;
        shadowSafe=shadowSafe && !ShadowGeometrySafe(object.data());faces[0].count=3;
        shadowSafe=shadowSafe && ShadowGeometrySafe(object.data());object[0x22+0x28]=1;
        printf("Capture shadow safety: visibleCachedVertexAndPolygonLimitsCheckedBeforeFixedEngineArrays=%u\n",shadowSafe);
        testRoot=root.data();GameState(true);HardwareFrameBridge::Unit first,second,changed;
        auto normalStart=Profile();
        bool ok=shadowSafe && Capture(object.data(),16,16,0,0,1,false,first) && first.skinned && first.skinned->mesh->vertices.size()==6 && first.stockRGBA.empty() && !first.stockSurfaces;
        bool skippedNormals=Profile().normalFaces==normalStart.normalFaces && Profile().uncachedNormalFacesSkipped>=normalStart.uncachedNormalFacesSkipped+2;
        ok=skippedNormals && ok;
        int move=65536;write(object,0x22+0x36+4,&move,4);DWORD tick=1;write(root,0x38A47,&tick,4);
        ok=ok && Capture(object.data(),16,16,0,0,1,false,second) && second.skinned->mesh==first.skinned->mesh && second.skinned->current.pieces[1].move[0]==65536 && second.skinned->previous && second.skinned->previous->tick==0;
        object[0x22+0x28]=3;HardwareFrameBridge::Unit ordered;
        bool cachedOrder=Capture(object.data(),16,16,0,0,1,false,ordered) && ordered.skinned->mesh->vertices.front().piece==0 && ordered.skinned->mesh->vertices.back().piece==1;
        object[0x22+0x28]=1;cachedOrder=Capture(object.data(),16,16,0,0,1,false,ordered) && ordered.skinned->mesh==first.skinned->mesh && cachedOrder;
        printf("Capture painter order: cachedBodyBeforeLiveTeamTrimAndVariantReuse=%u\n",cachedOrder);ok=ok && cachedOrder;
        // A unit whose visible pieces cannot be lit needs no8192-byte LUT copy.
        // Cache is stamped; shade is dynamic, so a cached dont-shade piece must
        // retain normals and reuse its mesh when shade is turned on again.
        const BYTE* oldProgram=ModelTestHost::State().program;std::vector<BYTE> lightingProgram(0xD0),lightingTable(8192);
        for(unsigned n=0;n<lightingTable.size();++n)lightingTable[n]=static_cast<BYTE>(n);
        const BYTE* lightingPointer=lightingTable.data();write(lightingProgram,0xC4,&lightingPointer,4);ModelTestHost::State().program=lightingProgram.data();
        DWORD lightingFlag=0x20000000;WORD lightingMode=0x20;write(unit,0x110,&lightingFlag,4);write(root,0x37F06,&lightingMode,2);
        object[0x22+0x28]=object[0x22+0x36+0x28]=5;auto shadeStart=Profile();HardwareFrameBridge::Unit dontCache,dontShade,cachedShade;
        bool shadeCopies=Capture(object.data(),16,16,0,0,1,false,dontCache) && !dontCache.skinned->lit && dontCache.Shade().empty();
        object[0x22+0x28]=3;object[0x22+0x36+0x28]=1;
        shadeCopies=Capture(object.data(),16,16,0,0,1,false,dontShade) && !dontShade.skinned->lit && dontShade.Shade().empty() && Profile().shadeTableBytes==shadeStart.shadeTableBytes && shadeCopies;
        object[0x22+0x28]=7;shadeCopies=Capture(object.data(),16,16,0,0,1,false,cachedShade) && cachedShade.skinned->lit && cachedShade.Shade().size()==8192 && Profile().shadeTableBytes==shadeStart.shadeTableBytes+8192 && shadeCopies;
        HardwareFrameBridge::Unit reusedShade,updatedShade;
        constexpr unsigned repeats=96;
        bool sharedShade=shadeCopies;
        for(unsigned n=0;n<repeats;++n)
            sharedShade=sharedShade && Capture(object.data(),16,16,0,0,1,false,reusedShade) && reusedShade.shade==cachedShade.shade;
        bool oneCopy=Profile().shadeTableBytes==shadeStart.shadeTableBytes+8192;
        lightingTable[4097]=171; // Change contents without changing the live address.
        bool updated=Capture(object.data(),16,16,0,0,1,false,updatedShade) &&
            updatedShade.shade!=cachedShade.shade && updatedShade.Shade()[4097]==171 &&
            cachedShade.Shade()[4097]==1 && Profile().shadeTableBytes==shadeStart.shadeTableBytes+16384;
        lightingPointer=nullptr;write(lightingProgram,0xC4,&lightingPointer,4);
        bool rejected=!Capture(object.data(),16,16,0,0,1,false,reusedShade);
        printf("Capture lighting R69: repeatedCaptures=%u oneOwnedCopy=%u oldTableSurvivesSameAddressChange=%u missingTableRefused=%u formerCopyBytes=%u currentStableCopyBytes=8192\n",
            repeats+1,sharedShade && oneCopy,updated,rejected,(repeats+1)*8192);
        ok=ok && sharedShade && oneCopy && updated && rejected;
        bool normalsRestored=shadeCopies && cachedShade.skinned->mesh==dontShade.skinned->mesh && cachedShade.skinned->mesh->vertices.front().normal.y<-.9f && dontCache.skinned->mesh->vertices.front().normal.y>.9f;
        object[0x22+0x28]=1;lightingFlag=0;lightingMode=0;write(unit,0x110,&lightingFlag,4);write(root,0x37F06,&lightingMode,2);ModelTestHost::State().program=oldProgram;
        printf("Capture lighting R41: uncachedNormalWorkSkipped=%u unshadedLutCopiesAvoided=%u shadeEnableReusesCorrectCachedNormals=%u\n",skippedNormals,shadeCopies,normalsRestored);ok=shadeCopies && normalsRestored && ok;
        ++faces[1].stateB;++nodes[0].tail[0];
        ok=ok && Capture(object.data(),16,16,0,0,1,false,changed) && changed.skinned->mesh==first.skinned->mesh && changed.skinned->previous;
        faces[1].color=4;
        ok=ok && Capture(object.data(),16,16,0,0,1,false,changed) && changed.skinned->mesh!=first.skinned->mesh && changed.skinned->previous && changed.skinned->current.model==first.skinned->current.model;
        faces[1].color=3;
        ok=ok && Capture(object.data(),16,16,0,0,1,false,changed) && changed.skinned->mesh==first.skinned->mesh;
        BYTE pixels[2][2]={{2,4},{3,4}};Image images[2]={};Face textured[2]={};WORD quad[]={0,1,3,2};
        for(unsigned i=0;i<2;++i){images[i].width=2;images[i].height=1;images[i].pixels=pixels[i];textured[i].count=4;textured[i].indices=quad;textured[i].stateA=reinterpret_cast<DWORD>(&images[i]);}
        nodes[0].faces=textured;nodes[0].faceCount=2;nodes[0].vertexCount=4;
        HardwareFrameBridge::Unit texturedFirst,texturedAgain;
        ok=ok && Capture(object.data(),16,16,0,0,1,false,texturedFirst) && Capture(object.data(),16,16,0,0,1,false,texturedAgain) && texturedFirst.skinned->mesh==texturedAgain.skinned->mesh && texturedAgain.skinned->mesh->atlas[0]==2 && texturedAgain.skinned->mesh->atlas[2]==3;
        ++images[0].reserved;++textured[0].stateB;++nodes[0].tail[1];
        ok=ok && Capture(object.data(),16,16,0,0,1,false,changed) && changed.skinned->mesh==texturedFirst.skinned->mesh;
        textured[0].stateA=reinterpret_cast<DWORD>(&images[1]);
        ok=ok && Capture(object.data(),16,16,0,0,1,false,changed) && changed.skinned->mesh!=texturedFirst.skinned->mesh && changed.skinned->current.model==texturedFirst.skinned->current.model;
        textured[0].stateA=reinterpret_cast<DWORD>(&images[0]);
        ok=ok && Capture(object.data(),16,16,0,0,1,false,changed) && changed.skinned->mesh==texturedFirst.skinned->mesh;
        textured[0].flags=4;HardwareFrameBridge::Unit flatTrim,slopingTrim;
        bool trim=Capture(object.data(),16,16,0,0,1,false,flatTrim) &&
            std::any_of(flatTrim.skinned->mesh->vertices.begin(),flatTrim.skinned->mesh->vertices.end(),[](const GpuModels::Vertex& v){return v.textured==2;});
        int sloping[12];memcpy(sloping,xyz,sizeof(sloping));sloping[4]=16384;nodes[0].vertices=sloping;
        trim=trim && Capture(object.data(),16,16,0,0,1,false,slopingTrim) &&
            std::none_of(slopingTrim.skinned->mesh->vertices.begin(),slopingTrim.skinned->mesh->vertices.end(),[](const GpuModels::Vertex& v){return v.textured==2;});
        nodes[0].vertices=xyz;textured[0].flags=0;ok=ok && trim;
        printf("Capture decals: flatOwnerBadgeEligibleSlopingOwnerWingKeepsPhysicalDepth=%u\n",trim);
        nodes[1].offset[0]+=65536;
        ok=ok && Capture(object.data(),16,16,0,0,1,false,changed) && changed.skinned->current.model!=texturedFirst.skinned->current.model && !changed.skinned->previous;
        nodes[1].offset[0]-=65536;
        if(ok)
        {
            auto swept=*texturedAgain.skinned;auto previous=swept.current;previous.tick=0;previous.tickStart=100;
            swept.current.tick=1;swept.current.tickStart=200;swept.current.body[2]=32768;
            swept.previous=std::make_shared<const UnitPose::Sample>(previous);
            unsigned w=0,h=0;int hx=0,hy=0;ok=Canvas(swept,w,h,hx,hy) && w>16 && texturedAgain.sourceWidth==16;
            for(int sample=0;sample<8 && ok;++sample)
            {
                UnitPose::Result pose;ok=UnitPose::Compose(swept.mesh->skeleton,swept.current,&previous,200+sample*12,1000,true,pose);
                for(const auto& vertex:swept.mesh->vertices)
                {auto p=UnitPose::Transform(pose.matrices[static_cast<size_t>(vertex.piece)],vertex.position);float x=p.x+hx,y=-p.z-p.y*.5f+hy;ok=ok && x>=1 && y>=1 && x<w-1 && y<h-1;}
            }
        }
        float remaining=.65f;write(unit,0x104,&remaining,4);DWORD state=0;write(unit,0x110,&state,4);
        HardwareFrameBridge::Unit building,mobile,water,finished;
        BYTE sequence[0x28+2*8]={};WORD frameCount=2;memcpy(sequence,&frameCount,2);
        for(unsigned n=0;n<2;++n){const Image* frame=&images[n];memcpy(sequence+0x28+n*8,&frame,4);}
        DWORD priorFlags=textured[0].flags;const BYTE* priorSequence=textured[0].sequence;
        textured[0].flags=6;textured[0].sequence=sequence;bool colourRebuild=true;
        for(unsigned n=0;n<32;++n)
        {
            player[0x96]=static_cast<BYTE>(n%10);
            HardwareFrameBridge::Unit recoloured;colourRebuild=Capture(object.data(),16,16,0,0,1,true,recoloured) && colourRebuild;
            if(colourRebuild)colourRebuild=recoloured.skinned->constructing && recoloured.skinned->mesh->atlas[0]==pixels[(n%10)%2][0] &&
                std::any_of(recoloured.skinned->mesh->vertices.begin(),recoloured.skinned->mesh->vertices.end(),[](const GpuModels::Vertex& vertex){return vertex.textured==2;});
        }
        printf("Capture team colour: repeatedMaterialRebuildDuringConstructionOwnsNewAtlasAndRetainsValidPose=%u\n",colourRebuild);
        ok=ok && colourRebuild;player[0x96]=0;textured[0].flags=priorFlags;textured[0].sequence=priorSequence;
        ok=ok && Capture(object.data(),16,16,0,0,1,true,mobile) && mobile.skinned->constructing &&
            mobile.skinned->nanoColors[0]==-1.f && mobile.skinned->nanoColors[1]==-1.f && mobile.skinned->nanoColors[2]==-1.f;
        state=0x20000000;write(unit,0x110,&state,4);
        ok=ok && Capture(object.data(),16,16,0,0,1,true,building) && building.skinned->constructing &&
            building.skinned->nanoColors[0]==-2.f && building.skinned->mesh==mobile.skinned->mesh;
        root[0x1427F]=10;
        ok=ok && Capture(object.data(),16,16,0,0,1,true,water) && water.skinned->waterMode==2 && water.skinned->waterCut==60 && water.skinned->water.size()==256;
        root[0x2A43]=1;
        ok=ok && Capture(object.data(),16,16,0,0,1,true,water) && water.skinned->waterMode==1;
        state|=0x200;write(unit,0x110,&state,4);
        ok=ok && Capture(object.data(),16,16,0,0,1,true,water) && water.skinned->waterMode==2;
        ok=ok && Capture(object.data(),16,16,0,0,1,false,water) && water.skinned->waterMode==0;
        root[0x1427F]=0;root[0x2A43]=0;remaining=0;write(unit,0x104,&remaining,4);
        std::vector<BYTE> childUnit=unit,childObject=object;
        pointer=childUnit.data();write(childObject,0xC,&pointer,4);pointer=childObject.data()+0x22;write(childObject,0x1E,&pointer,4);
        pointer=childObject.data();write(childUnit,0x9E,&pointer,4);remaining=.65f;write(childUnit,0x104,&remaining,4);
        std::array<int,3> childPosition={{3*65536,2*65536,5*65536}};write(childUnit,0x6A,&childPosition,sizeof(childPosition));
        pointer=childUnit.data();write(unit,0x8A,&pointer,4);
        ok=ok && Capture(object.data(),16,16,0,0,1,true,finished) && !finished.skinned->constructing && finished.attached.size()==1 &&
            finished.attached[0].unit->skinned->constructing && finished.attached[0].unit->skinned->nanoColors[0]==-2.f &&
            finished.attached[0].offset.x==3 && finished.attached[0].offset.y==2 && finished.attached[0].offset.z==-5;
        remaining=0;write(childUnit,0x104,&remaining,4);
        ok=ok && Capture(object.data(),16,16,0,0,1,true,finished) && finished.attached.size()==1 && !finished.attached[0].unit->skinned->constructing;
        // Retail 0x459200 runs one waterline pass using the parent's sonar bit (0x200).
        // An attached underwater child without its own 0x200 inherits parent waterMode.
        root[0x1427F]=10;root[0x2A43]=1;
        DWORD parentSonar=0x20000200u,childNoSonar=0x20000000u;
        write(unit,0x110,&parentSonar,4);write(childUnit,0x110,&childNoSonar,4);
        HardwareFrameBridge::Unit subWater;
        bool attachedWater=Capture(object.data(),16,16,0,0,1,true,subWater) && subWater.skinned->waterMode==2 &&
            subWater.attached.size()==1 && subWater.attached[0].unit->skinned->waterMode==2 &&
            subWater.attached[0].unit->skinned->waterCut==58.f && subWater.attached[0].unit->skinned->water.size()==256;
        DWORD parentNoSonar=0x20000000u;write(unit,0x110,&parentNoSonar,4);
        attachedWater=Capture(object.data(),16,16,0,0,1,true,subWater) && subWater.skinned->waterMode==1 &&
            subWater.attached.size()==1 && subWater.attached[0].unit->skinned->waterMode==1 &&
            subWater.attached[0].unit->skinned->water.empty() && attachedWater;
        // Digger child under a normal parent still uses the parent's bias (50), not 125.
        std::vector<BYTE> diggerDef=definition;DWORD diggerFlag=0x40000000u;write(diggerDef,0x241,&diggerFlag,4);
        pointer=diggerDef.data();write(childUnit,0x92,&pointer,4);write(unit,0x110,&parentSonar,4);
        attachedWater=Capture(object.data(),16,16,0,0,1,true,subWater) && subWater.attached.size()==1 &&
            subWater.attached[0].unit->skinned->waterMode==2 && subWater.attached[0].unit->skinned->waterCut==58.f && attachedWater;
        pointer=definition.data();write(childUnit,0x92,&pointer,4);
        root[0x1427F]=0;root[0x2A43]=0;write(unit,0x110,&state,4);write(childUnit,0x110,&state,4);
        printf("Capture attached water: attachedCargoInheritsParentWaterlinePolicy=%u\n",attachedWater);ok=ok && attachedWater;
        pointer=childUnit.data();write(childUnit,0x8E,&pointer,4);
        ok=ok && !Capture(object.data(),16,16,0,0,1,true,finished);
        pointer=nullptr;write(unit,0x8A,&pointer,4);
        ok=ok && Capture(object.data(),16,16,0,0,1,true,finished) && finished.attached.empty();
        definition[0x22B]=8;
        ok=ok && Capture(object.data(),16,16,0,0,1,true,finished); // Empty transport is a normal model.
        pointer=childUnit.data();write(unit,0x8A,&pointer,4);pointer=nullptr;write(childUnit,0x8E,&pointer,4);
        DWORD hiddenCargo=0x20000;write(childUnit,0x110,&hiddenCargo,4);
        ok=ok && Capture(object.data(),16,16,0,0,1,true,finished) && finished.attached.empty();
        hiddenCargo=0;write(childUnit,0x110,&hiddenCargo,4);
        ok=ok && Capture(object.data(),16,16,0,0,1,true,finished) && finished.attached.size()==1;
        pointer=nullptr;write(unit,0x8A,&pointer,4);definition[0x22B]=0;
        WORD cloakFlags=4;write(unit,0x10E,&cloakFlags,2);HardwareFrameBridge::Unit cloaked;
        bool cloakCapture=Capture(object.data(),16,16,0,0,1,true,cloaked) && cloaked.opacity==.5f && cloaked.blend && cloaked.blend->size()==65536;
        cloakFlags=0;write(unit,0x10E,&cloakFlags,2);
        cloakCapture=Capture(object.data(),16,16,0,0,1,true,finished) && finished.opacity==1 && !finished.blend && cloakCapture;
        // Retail 0x459200 ignores child cIsCloaked&4 in attached groups and
        // applies root cIsCloaked&4 to the whole depth-composited group.
        pointer=childUnit.data();write(unit,0x8A,&pointer,4);pointer=nullptr;write(childUnit,0x8E,&pointer,4);
        cloakFlags=4;write(childUnit,0x10E,&cloakFlags,2);
        cloakCapture=Capture(object.data(),16,16,0,0,1,true,finished) && finished.opacity==1 && !finished.blend &&
            finished.attached.size()==1 && finished.attached[0].unit->opacity==1 && !finished.attached[0].unit->blend && cloakCapture;
        cloakFlags=4;write(unit,0x10E,&cloakFlags,2);
        cloakCapture=Capture(object.data(),16,16,0,0,1,true,cloaked) && cloaked.opacity==.5f && cloaked.blend && cloaked.blend->size()==65536 &&
            cloaked.attached.size()==1 && cloaked.attached[0].unit->opacity==1 && !cloaked.attached[0].unit->blend && cloakCapture;
        cloakCapture=!Capture(object.data(),16,16,0,0,1,false,cloaked) && cloakCapture;
        cloakFlags=0;write(unit,0x10E,&cloakFlags,2);write(childUnit,0x10E,&cloakFlags,2);
        pointer=nullptr;write(unit,0x8A,&pointer,4);
        printf("Capture cloak: visibleCloakedRootHasOwnedBlendAndNormalRootReturnsOpaque=%u\n",cloakCapture);ok=ok && cloakCapture;
        // 3DO map features (Dragon's Teeth, corpses) share one singleton Feature_Unit
        // at main+0x1420F with distinct Object3do instances; each must get a distinct
        // sample.identity so VisualMotion never interpolates between neighbouring features.
        std::vector<BYTE> featureObject2=object;pointer=featureObject2.data()+0x22;write(featureObject2,0x1E,&pointer,4);
        pointer=unit.data();write(root,0x1420F,&pointer,4);
        HardwareFrameBridge::Unit feat1,feat2;
        bool featureIdentity=Capture(object.data(),16,16,0,0,1,true,feat1) && Capture(featureObject2.data(),16,16,0,0,1,true,feat2) &&
            feat1.skinned->current.identity!=feat2.skinned->current.identity &&
            (feat1.skinned->current.identity>>32)==0xFFFF0000ull && (feat2.skinned->current.identity>>32)==0xFFFF0000ull;
        pointer=nullptr;write(root,0x1420F,&pointer,4);
        printf("Capture features: sharedFeatureUnitUsesDistinctObject3doIdentity=%u\n",featureIdentity);ok=ok && featureIdentity;
        int largeMove=600*65536;write(object,0x22+4,&largeMove,4);
        ok=ok && Capture(object.data(),16,16,0,0,1,true,finished) && finished.width>512 && finished.height<=2048;
        largeMove=0;write(object,0x22+4,&largeMove,4);
        ModelOptions::SetSmooth(false);ModelOptions::SetAA(0);
        ok=ok && Capture(object.data(),16,16,0,0,1,true,finished) && !finished.skinned->smooth && finished.rasterScale==1;
        bool aa=ModelOptions::LegacyAA(0)==0 && ModelOptions::LegacyAA(1)==2 && ModelOptions::LegacyAA(2)==4;
        for(unsigned level=0;level<=4;++level)
        {
            ModelOptions::SetAA(level);HardwareFrameBridge::Unit variant;
            aa=Capture(object.data(),16,16,0,0,1,true,variant) && aa;
            aa=aa && variant.rasterScale==ModelOptions::Scale() && variant.rasterScaleY==ModelOptions::ScaleY() && variant.rasterScale*variant.rasterScaleY==(1u<<level);
        }
        printf("Capture AA: off2x4x8x16xExactSampleGridsAndLegacyPreferenceMigration=%u\n",aa);ok=ok && aa;
        ModelOptions::SetSmooth(true);ModelOptions::SetAA(4);
        auto ghostMesh=PreviewMesh({{{0,0,0},{8,0,0},{8,0,-8},{0,0,-8}}});
        HardwareFrameBridge::Unit ghost;
        ok=ok && ghostMesh && Preview(ghostMesh,4,-2,165,128,250,ghost) && ghost.skinned->constructing && ghost.skinned->nanoThreshold==-128 && ghost.skinned->nanoColors[0]==-2 && ghost.skinned->nanoColors[1]==250 && ghost.skinned->wireIndex==165;
        ok=ok && Preview(ghostMesh,4,170,165,0,250,ghost) && ghost.skinned->nanoColors[0]==170 && ghost.skinned->nanoColors[1]==170;
        // ForgetPoseHistory clears smooth-motion pose history so a factory-pad snap does not whip-spin,
        // and a finished unit's history is not carried into a new nanoframe in the same recycled Object3do.
        {
            HardwareFrameBridge::Unit sampleA,sampleB;
            float built=0;write(unit,0x104,&built,4);
            DWORD poseTick=10;write(root,0x38A47,&poseTick,4);
            bool poseReset=Capture(object.data(),16,16,0,0,1,true,sampleA);
            poseTick=11;write(root,0x38A47,&poseTick,4);
            poseReset=poseReset && Capture(object.data(),16,16,0,0,1,true,sampleB) && sampleB.skinned->previous; // control: history kept
            ForgetPoseHistory(object.data());
            poseTick=12;write(root,0x38A47,&poseTick,4);
            poseReset=poseReset && Capture(object.data(),16,16,0,0,1,true,sampleA) && !sampleA.skinned->previous;
            float rebuilt=.65f;write(unit,0x104,&rebuilt,4);
            poseTick=13;write(root,0x38A47,&poseTick,4);
            poseReset=poseReset && Capture(object.data(),16,16,0,0,1,true,sampleB) && !sampleB.skinned->previous; // finished -> nanoframe
            poseTick=14;write(root,0x38A47,&poseTick,4);
            poseReset=poseReset && Capture(object.data(),16,16,0,0,1,true,sampleA) && sampleA.skinned->previous; // nanoframe keeps history
            write(unit,0x104,&built,4);write(root,0x38A47,&tick,4);
            printf("Capture pose history: forgetAndRecycledNanoframeDropPreviousPose=%u\n",poseReset);ok=ok && poseReset;
        }
        pointer=object.data()+0x23;write(object,0x1E,&pointer,4);faces[1].color=5;
        HardwareFrameBridge::Unit refused;ok=ok && !Capture(object.data(),16,16,0,0,1,false,refused);
        HardwareFrameBridge::Unit effect,effectAgain;std::array<WORD,3> effectAngles={{123,456,789}};
        bool effects=CaptureEffect(&nodes[0],effectAngles,effect) && CaptureEffect(&nodes[0],effectAngles,effectAgain) &&
            effect.skinned->mesh==effectAgain.skinned->mesh && effect.skinned->mesh->skeleton.joints.size()==1 &&
            effect.skinned->mesh->skeleton.joints[0].offset==std::array<int32_t,3>{{0,0,0}} &&
            effect.skinned->current.body==std::array<uint16_t,3>{{789,456,123}} && !effect.skinned->lit && !effect.skinned->smooth;
        printf("Capture effects: singleNodeIgnoresUnitOwnerOffsetsAndChildrenOwnsMaterialsRemapsAnglesAndReusesGeometry=%u\n",effects);ok=ok && effects;
#include "../../tools/model-capture-cache-checks.inl"
        GameState(false);testRoot=nullptr;
        ok=ok && first.skinned && first.skinned->mesh->skeleton.joints[1].offset[0]==4*65536;
        return ok;
    }
#endif
}

#endif // HARDWARE_RENDERER_ENABLE
