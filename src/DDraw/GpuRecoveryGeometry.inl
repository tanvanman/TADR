// Optional, frame-owned CPU geometry for the rare stock-overlap path only.
// Ordinary GPU model rendering does not create this data.
namespace
{
    struct RecoveryTriangle
    {
        UnitPose::Vec3 p[3];float x[3]={},y[3]={},rows[3]={},determinant=0;
        int left=0,right=0,top=0,bottom=0;size_t source=0;
    };
    inline const Vertex* RecoverySourceVertices(const Instance& i,size_t at)
    {
        const size_t staticCount=i.mesh->vertices.size();
        return at<staticCount?&i.mesh->vertices[at]:&i.animVertices[at-staticCount];
    }
    inline size_t RecoveryVertexCount(const Instance& i)
    {
        return i.mesh->vertices.size()+i.animVertices.size();
    }
    void ProjectRecoveryTriangle(const Instance& i,const UnitPose::Result& posed,size_t at,int hotX,int hotY,UnitPose::Vec3 origin,RecoveryTriangle& out)
    {
        out.determinant=0;out.source=at;const Vertex* v=RecoverySourceVertices(i,at);
        if(i.shadow!=0 && !(posed.flags[static_cast<unsigned>(v[0].piece)]&2))return;
        auto& p=out.p;auto& x=out.x;auto& y=out.y;auto& rows=out.rows;
        for(unsigned k=0;k<3;++k)
        {
            unsigned piece=static_cast<unsigned>(v[k].piece);const auto& m=posed.matrices[piece];
            p[k]=UnitPose::Transform(m,v[k].position);p[k].x+=origin.x;p[k].y+=origin.y;p[k].z+=origin.z;
            x[k]=p[k].x+(i.shadow==1?p[k].y*.25f:0)+hotX;y[k]=-p[k].z-p[k].y*(i.shadow==1?.25f:.5f)+hotY;
            rows[k]=-1;
            if(i.lit && PieceShaded(posed.flags[piece]))
            {
                auto n=v[k].normal;float nx=m[0]*n.x+m[1]*n.y+m[2]*n.z,ny=m[4]*n.x+m[5]*n.y+m[6]*n.z,nz=m[8]*n.x+m[9]*n.y+m[10]*n.z;
                int row=static_cast<int>((nx*i.sun.x+ny*i.sun.y+nz*i.sun.z)*i.shadeScale)&31;
                rows[k]=static_cast<float>(row?row:i.zeroShade);
            }
        }
        out.determinant=(x[1]-x[0])*(y[2]-y[0])-(y[1]-y[0])*(x[2]-x[0]);
        if(out.determinant<=1e-8f)return;
        out.left=static_cast<int>(floorf((std::min)(x[0],(std::min)(x[1],x[2]))));
        out.right=static_cast<int>(ceilf((std::max)(x[0],(std::max)(x[1],x[2]))));
        out.top=static_cast<int>(floorf((std::min)(y[0],(std::min)(y[1],y[2]))));
        out.bottom=static_cast<int>(ceilf((std::max)(y[0],(std::max)(y[1],y[2]))));return;
    }
    struct RecoveryEntry
    {
        std::weak_ptr<const Mesh> mesh;const Mesh* meshAddress=nullptr;
#ifdef TADR_MODEL_TEST
        std::shared_ptr<const Mesh> legacyOwner;
#endif
        UnitPose::Sample sample;uint64_t frame=0;
        bool lit=false;uint8_t shadow=0;UnitPose::Vec3 origin,sun;int hotX=0,hotY=0;float shadeScale=0,zeroShade=0;
        std::vector<RecoveryTriangle> triangles;
        int cellLeft=0,cellTop=0;unsigned cellColumns=0,cellRows=0;
        std::vector<unsigned> cellOffsets,cellTriangles;
        size_t CellBytes()const{return (cellOffsets.capacity()+cellTriangles.capacity())*sizeof(unsigned);}
        void BuildCells(size_t budget)
        {
            if(triangles.size()<64)return;
            int left=2048,top=2048,right=0,bottom=0;
            for(const auto& t:triangles){left=(std::min)(left,(std::max)(0,t.left));top=(std::min)(top,(std::max)(0,t.top));right=(std::max)(right,(std::min)(2048,t.right));bottom=(std::max)(bottom,(std::min)(2048,t.bottom));}
            if(left>=right || top>=bottom)return;
            cellLeft=left/32;cellTop=top/32;cellColumns=(right-1)/32-cellLeft+1;cellRows=(bottom-1)/32-cellTop+1;
            size_t cells=static_cast<size_t>(cellColumns)*cellRows;
            auto visit=[&](const RecoveryTriangle& t,auto&& fn)
            {
                int l=(std::max)(0,t.left)/32,tt=(std::max)(0,t.top)/32,r=((std::min)(2048,t.right)-1)/32,b=((std::min)(2048,t.bottom)-1)/32;
                if(t.right<=0 || t.bottom<=0 || t.left>=2048 || t.top>=2048)return;
                for(int y=tt;y<=b;++y)for(int x=l;x<=r;++x)fn(static_cast<size_t>(y-cellTop)*cellColumns+x-cellLeft);
            };
            size_t references=0;
            for(const auto& t:triangles)
            {
                int l=(std::max)(0,t.left),tt=(std::max)(0,t.top),r=(std::min)(2048,t.right),b=(std::min)(2048,t.bottom);
                if(l>=r || tt>=b)continue;references+=static_cast<size_t>((r-1)/32-l/32+1)*((b-1)/32-tt/32+1);
                if(references>262144)return;
            }
            // No increased recovery budget; large faces/inputs use the old scan.
            if(references>262144 || (cells+1+references)*sizeof(unsigned)>budget)return;
            cellOffsets.assign(cells+1,0);for(const auto& t:triangles)visit(t,[&](size_t cell){++cellOffsets[cell+1];});
            for(size_t n=1;n<cellOffsets.size();++n)cellOffsets[n]+=cellOffsets[n-1];
            cellTriangles.resize(references);auto next=cellOffsets;
            for(unsigned n=0;n<triangles.size();++n)visit(triangles[n],[&](size_t cell){cellTriangles[next[cell]++]=n;});
            // Each cell retains source triangle order, including equal depths.
        }
        bool Cell(const RECT& clip,size_t& start,size_t& count)const
        {
            if(cellOffsets.empty() || clip.left/32!=(clip.right-1)/32 || clip.top/32!=(clip.bottom-1)/32)return false;
            int x=clip.left/32-cellLeft,y=clip.top/32-cellTop;
            if(x<0 || y<0 || x>=static_cast<int>(cellColumns) || y>=static_cast<int>(cellRows)){start=count=0;return true;}
            size_t cell=static_cast<size_t>(y)*cellColumns+x;start=cellOffsets[cell];count=cellOffsets[cell+1]-start;return true;
        }
        bool Matches(const Instance& i,int x,int y,UnitPose::Vec3 o)const
        {
            if(meshAddress!=i.mesh.get() || mesh.expired() || mesh.owner_before(i.mesh) || i.mesh.owner_before(mesh) || lit!=i.lit || shadow!=i.shadow || hotX!=x || hotY!=y || origin.x!=o.x || origin.y!=o.y || origin.z!=o.z ||
                sun.x!=i.sun.x || sun.y!=i.sun.y || sun.z!=i.sun.z || shadeScale!=i.shadeScale || zeroShade!=i.zeroShade || sample.body!=i.current.body || sample.pieces.size()!=i.current.pieces.size())return false;
            for(size_t p=0;p<sample.pieces.size();++p){const auto& a=sample.pieces[p];const auto& b=i.current.pieces[p];if(a.move!=b.move || a.turn!=b.turn || a.flags!=b.flags)return false;}return true;
        }
    };
}
struct RecoveryGeometry {std::vector<RecoveryEntry> entries;size_t accountedBytes=0;bool pooled=false;};
bool SpatialRecoveryReady(const RecoveryGeometry* geometry)
{return geometry && std::any_of(geometry->entries.begin(),geometry->entries.end(),[](const RecoveryEntry& entry){return !entry.cellOffsets.empty();});}

namespace
{
    struct PooledRecovery {uintptr_t identity=0;std::shared_ptr<RecoveryGeometry> geometry;};
    std::list<PooledRecovery> recoveryPool;
    std::map<uintptr_t,std::list<PooledRecovery>::iterator> recoveryPoolIndex;
    uint64_t recoveryPoolHits=0,recoveryPoolBuilds=0,recoveryFrame=0,recoveryReplacements=0;size_t recoveryPoolBytes=0;
#ifdef TADR_MODEL_TEST
    bool testPersistentRecovery=false,testRecoveryPressure=false;
#endif
    size_t RecoveryEntryCharge(const RecoveryEntry& e)
    {
        size_t bytes=e.triangles.capacity()*sizeof(RecoveryTriangle)+e.sample.pieces.capacity()*sizeof(UnitPose::Fields)+e.CellBytes()+sizeof(RecoveryEntry);
#ifdef TADR_MODEL_TEST
        if(e.legacyOwner)bytes+=e.legacyOwner->vertices.capacity()*sizeof(Vertex)+e.legacyOwner->atlas.capacity()+e.legacyOwner->skeleton.joints.capacity()*sizeof(UnitPose::Joint);
#endif
        return bytes;
    }
    size_t RecoveryCharge(const RecoveryGeometry& cache)
    {size_t bytes=sizeof(RecoveryGeometry)+128;for(const auto& e:cache.entries)bytes+=RecoveryEntryCharge(e);return bytes;}
    size_t PoolBytes(){return recoveryPoolBytes;}
    void AccountRecovery(RecoveryGeometry& cache)
    {
        if(!cache.pooled)return;size_t bytes=RecoveryCharge(cache);recoveryPoolBytes=recoveryPoolBytes-cache.accountedBytes+bytes;cache.accountedBytes=bytes;
    }
    unsigned RecoveryIdentityLimit(){return recovery46?1024:256;}
    void TrimRecoveryPool()
    {
        while(!recoveryPool.empty() && (recoveryPool.size()>RecoveryIdentityLimit() || recoveryPoolBytes>16*1024*1024))
        {auto old=recoveryPool.begin();recoveryPoolBytes-=old->geometry->accountedBytes;old->geometry->pooled=false;old->geometry->accountedBytes=0;recoveryPoolIndex.erase(old->identity);recoveryPool.erase(old);}
    }
}
RecoveryCacheProfile RecoveryCacheStatistics(){RecoveryCacheProfile p;p.hits=recoveryPoolHits;p.builds=recoveryPoolBuilds;p.replacements=recoveryReplacements;p.entries=recoveryPool.size();p.bytes=PoolBytes();return p;}
void BeginRecoveryFrame(){++recoveryFrame;}
void ClearRecoveryCache(){for(auto& p:recoveryPool){p.geometry->pooled=false;p.geometry->accountedBytes=0;}recoveryPoolIndex.clear();recoveryPool.clear();recoveryPoolBytes=0;}
std::shared_ptr<RecoveryGeometry> CreateRecoveryGeometry(uintptr_t identity,size_t* remaining)
{
#ifdef TADR_MODEL_TEST
    if(!testPersistentRecovery)identity=0;
#endif
    try
    {
        if(!identity)return std::make_shared<RecoveryGeometry>();
        auto found=recoveryPoolIndex.find(identity);if(found!=recoveryPoolIndex.end())
        {
            size_t charge=found->second->geometry->accountedBytes;
            if(remaining && charge>*remaining)return std::make_shared<RecoveryGeometry>();
            if(remaining)*remaining-=charge;
            ++recoveryPoolHits;recoveryPool.splice(recoveryPool.end(),recoveryPool,found->second);return found->second->geometry;
        }
        auto made=std::make_shared<RecoveryGeometry>();PooledRecovery entry;entry.identity=identity;entry.geometry=made;
        recoveryPool.push_back(std::move(entry));auto at=--recoveryPool.end();try{recoveryPoolIndex.emplace(identity,at);}catch(...){recoveryPool.erase(at);return made;}
        made->pooled=true;AccountRecovery(*made);TrimRecoveryPool();return made;
    }catch(...){return nullptr;}
}
namespace
{
    const RecoveryEntry* RecoveryEntryFor(RecoveryGeometry* cache,const Instance& i,int hotX,int hotY,UnitPose::Vec3 origin,size_t* remaining)
    {
        if(!cache || !remaining)return nullptr;
        for(auto& entry:cache->entries)if(entry.Matches(i,hotX,hotY,origin)){entry.frame=recoveryFrame;return &entry;}
        size_t count=RecoveryVertexCount(i)/3,estimate=count*sizeof(RecoveryTriangle)+i.current.pieces.size()*sizeof(UnitPose::Fields)+2*sizeof(RecoveryEntry);
        if(estimate>4*1024*1024 || estimate>*remaining)return nullptr;
        // Reused identities never reuse a mismatching pose. Retire old variants
        // instead of permanently disabling geometry preparation after 32 turns.
        if(cache->entries.size()>=32 && std::none_of(cache->entries.begin(),cache->entries.end(),[](const RecoveryEntry& e){return e.frame!=recoveryFrame;})){cache->entries.clear();AccountRecovery(*cache);}
        try
        {
            UnitPose::Result posed;if(!UnitPose::Compose(i.mesh->skeleton,i.current,nullptr,0,0,false,posed))return nullptr;
            RecoveryEntry entry;entry.frame=recoveryFrame;entry.mesh=i.mesh;entry.meshAddress=i.mesh.get();
#ifdef TADR_MODEL_TEST
            if(!recovery46)entry.legacyOwner=i.mesh;
#endif
            entry.sample=i.current;entry.hotX=hotX;entry.hotY=hotY;entry.origin=origin;entry.sun=i.sun;entry.lit=i.lit;entry.shadow=i.shadow;entry.shadeScale=i.shadeScale;entry.zeroShade=i.zeroShade;
            entry.triangles.reserve(count);
            RecoveryTriangle triangle;for(size_t at=0,total=RecoveryVertexCount(i);at<total;at+=3){ProjectRecoveryTriangle(i,posed,at,hotX,hotY,origin,triangle);if(triangle.determinant>1e-8f)entry.triangles.push_back(triangle);}
            size_t actual=entry.triangles.capacity()*sizeof(RecoveryTriangle)+entry.sample.pieces.capacity()*sizeof(UnitPose::Fields)+2*sizeof(RecoveryEntry);
            if(actual>*remaining || actual>4*1024*1024)return nullptr;
            try{if(recoveryCells)entry.BuildCells((std::min)(*remaining-actual,4*1024*1024-actual));}catch(...){entry.cellOffsets.clear();entry.cellTriangles.clear();}
            actual+=entry.CellBytes();if(actual>*remaining || actual>4*1024*1024){std::vector<unsigned>().swap(entry.cellOffsets);std::vector<unsigned>().swap(entry.cellTriangles);actual=entry.triangles.capacity()*sizeof(RecoveryTriangle)+entry.sample.pieces.capacity()*sizeof(UnitPose::Fields)+2*sizeof(RecoveryEntry);}
            auto stale=cache->entries.end();size_t charge=RecoveryEntryCharge(entry);
            bool pressure=cache->entries.size()>=32 || charge>16*1024*1024 || recoveryPoolBytes>16*1024*1024-charge;
#ifdef TADR_MODEL_TEST
            pressure=pressure || testRecoveryPressure;
#endif
            if(pressure)for(auto at=cache->entries.begin();at!=cache->entries.end();++at)if(at->frame!=recoveryFrame && (stale==cache->entries.end() || at->frame<stale->frame))stale=at;
            RecoveryEntry* result=nullptr;
            if(stale!=cache->entries.end()){*stale=std::move(entry);result=&*stale;++recoveryReplacements;}
            else{cache->entries.push_back(std::move(entry));result=&cache->entries.back();}
            *remaining-=actual;++recoveryPoolBuilds;AccountRecovery(*cache);TrimRecoveryPool();return result;
        }catch(...){return nullptr;}
    }
}
// Visit each pixel's triangles in original source order. Different cells are
// independent even for construction/depth passes; no interpolation arithmetic changes.
namespace
{
    template<class Draw> bool VisitRecoveryTriangles(const RecoveryEntry* cached,const Instance& i,const UnitPose::Result& posed,
        int hotX,int hotY,UnitPose::Vec3 origin,const RECT& clip,Draw&& draw)
    {
        bool grid=recovery46 && recoveryCells && cached && !cached->cellOffsets.empty();
        int step=grid?32:2048;
        for(int ty=grid?(clip.top/32)*32:clip.top;ty<clip.bottom;ty+=step)
        for(int tx=grid?(clip.left/32)*32:clip.left;tx<clip.right;tx+=step)
        {
            RECT region=clip;if(grid){region.left=(std::max)(clip.left,static_cast<LONG>(tx));region.top=(std::max)(clip.top,static_cast<LONG>(ty));region.right=(std::min)(clip.right,static_cast<LONG>(tx+32));region.bottom=(std::min)(clip.bottom,static_cast<LONG>(ty+32));}
            size_t count=cached?cached->triangles.size():RecoveryVertexCount(i)/3,start=0;
            bool cell=cached && recoveryCells && cached->Cell(region,start,count);RecoveryTriangle temporary;
            for(size_t n=0;n<count;++n)
            {
                const RecoveryTriangle* triangle;
                if(cached)triangle=&cached->triangles[cell?cached->cellTriangles[start+n]:n];
                else{ProjectRecoveryTriangle(i,posed,n*3,hotX,hotY,origin,temporary);triangle=&temporary;}
                if(!draw(*triangle,region))return false;
            }
        }
        return true;
    }
}
#ifdef TADR_MODEL_TEST
void AllowRecovery46(bool enabled,bool persistent)
{if(recovery46!=enabled || testPersistentRecovery!=persistent)ClearRecoveryCache();recovery46=enabled;testPersistentRecovery=persistent;}
#endif
#ifdef TADR_MODEL_TEST
bool RecoveryPoolChecks()
{
    ClearRecoveryCache();testPersistentRecovery=true;auto mesh=std::make_shared<Mesh>();mesh->skeleton.joints.resize(1);mesh->atlasWidth=mesh->atlasHeight=1;mesh->atlas={2};
    Vertex v;v.index=2;v.normal={0,1,0};for(auto p:{UnitPose::Vec3{0,0,0},UnitPose::Vec3{8,0,0},UnitPose::Vec3{0,0,-8}}){v.position=p;mesh->vertices.push_back(v);}
    Instance unit;unit.mesh=mesh;unit.current.pieces.resize(1);unit.current.pieces[0].flags=7;unit.lit=true;unit.sun={1,1,1};
    auto first=CreateRecoveryGeometry(123);size_t budget=16*1024*1024;auto original=RecoveryEntryFor(first.get(),unit,8,8,{},&budget);bool good=original!=nullptr;
    auto again=CreateRecoveryGeometry(123);budget=16*1024*1024;good=good && again==first && RecoveryEntryFor(again.get(),unit,8,8,{},&budget)==original;
    size_t none=0;auto refused=CreateRecoveryGeometry(123,&none);good=good && refused!=first && refused->entries.empty() && none==0;
    for(unsigned n=0;n<80;++n){unit.current.pieces[0].turn[1]=static_cast<WORD>(n*127);budget=16*1024*1024;auto entry=RecoveryEntryFor(again.get(),unit,8,8,{},&budget);good=good && entry && entry->Matches(unit,8,8,{});}
    unit.current.pieces[0].flags=1;budget=16*1024*1024;auto changed=RecoveryEntryFor(again.get(),unit,9,8,{1,0,0},&budget);good=good && changed && changed->Matches(unit,9,8,{1,0,0});
    auto other=std::make_shared<Mesh>(*mesh);unit.mesh=other;budget=16*1024*1024;auto changedMesh=RecoveryEntryFor(again.get(),unit,9,8,{1,0,0},&budget);good=good && changedMesh && changedMesh->mesh.lock()==other;
    for(unsigned n=0;n<1300;++n)CreateRecoveryGeometry(1000+n);auto large=std::make_shared<Mesh>(*mesh);large->vertices.clear();for(unsigned n=0;n<2000;++n)large->vertices.insert(large->vertices.end(),mesh->vertices.begin(),mesh->vertices.end());unit.mesh=large;
    for(unsigned n=0;n<32;++n){auto held=CreateRecoveryGeometry(10000+n);budget=16*1024*1024;good=RecoveryEntryFor(held.get(),unit,8,8,{},&budget)!=nullptr && good;}
    auto stats=RecoveryCacheStatistics();good=good && stats.entries<=RecoveryIdentityLimit() && stats.bytes<=16*1024*1024;
    printf("Recovery reuse R32: exactPoseFlagsMeshOriginAndHotspotGuards=%u survivesEightyPoseChanges=1 poolEntries=%u poolKiB=%u maximumMiB=16 oldEnginePointersNeverFollowed=1\n",good,static_cast<unsigned>(stats.entries),static_cast<unsigned>(stats.bytes/1024));
    ClearRecoveryCache();testPersistentRecovery=false;return good;
}
#endif

#ifdef TADR_MODEL_TEST
bool RecoveryEpochChecks()
{
    ClearRecoveryCache();testPersistentRecovery=true;testRecoveryPressure=true;bool good=true;
    auto mesh=std::make_shared<Mesh>();mesh->skeleton.joints.resize(1);mesh->atlasWidth=mesh->atlasHeight=1;mesh->atlas={2};Vertex vertex;vertex.index=2;
    for(auto p:{UnitPose::Vec3{0,0,0},UnitPose::Vec3{8,0,0},UnitPose::Vec3{0,0,-8}}){vertex.position=p;mesh->vertices.push_back(vertex);}
    Instance i;i.mesh=mesh;i.current.pieces.resize(1);i.current.pieces[0].flags=3;auto cache=CreateRecoveryGeometry(44001);
    for(unsigned frame=0;frame<100;++frame)
    {
        BeginRecoveryFrame();size_t budget=16*1024*1024;i.current.body[1]=static_cast<WORD>(frame*157);
        auto entry=RecoveryEntryFor(cache.get(),i,8,8,{},&budget);good=entry && cache->entries.size()==1 && entry->Matches(i,8,8,{}) && good;
        size_t retained=budget;good=RecoveryEntryFor(cache.get(),i,8,8,{},&budget)==entry && retained==budget && good;
        size_t sum=0;for(const auto& p:recoveryPool)sum+=RecoveryCharge(*p.geometry);good=sum==PoolBytes() && good;
    }
    // Distinct same-frame attachment/origin variants must survive until the
    // next frame; replacing stale entries cannot invalidate a current variant.
    BeginRecoveryFrame();size_t budget=16*1024*1024;
    for(unsigned n=0;n<8;++n)good=RecoveryEntryFor(cache.get(),i,8,8,{float(n),0,0},&budget)!=nullptr && good;
    good=cache->entries.size()==8 && good;
    for(unsigned n=0;n<8;++n){auto entry=RecoveryEntryFor(cache.get(),i,8,8,{float(n),0,0},&budget);good=entry && entry->Matches(i,8,8,{float(n),0,0}) && good;}
    ClearRecoveryCache();good=!cache->pooled && PoolBytes()==0 && good;
    // A still-held, evicted geometry cannot debit another pool's accounting.
    budget=16*1024*1024;i.current.body[1]++;good=RecoveryEntryFor(cache.get(),i,8,8,{},&budget)!=nullptr && PoolBytes()==0 && good;
    testRecoveryPressure=false;auto cycle=CreateRecoveryGeometry(44002);uint64_t firstCycle=0;
    for(unsigned n=0;n<16;++n){BeginRecoveryFrame();budget=16*1024*1024;i.current.body[1]=static_cast<WORD>((n%8)*512);good=RecoveryEntryFor(cycle.get(),i,8,8,{},&budget)!=nullptr && good;if(n==7)firstCycle=recoveryPoolBuilds;}
    good=cycle->entries.size()==8 && firstCycle==recoveryPoolBuilds && good;
    printf("Recovery cache R44: movingFrames=100 pressureBoundedPosesCurrentAttachmentsExactAccountingDetachedOwnersAndLowPressureAnimationCycleReuse=%u cycleEntries=%u capMiB=16\n",good,unsigned(cycle->entries.size()));
    ClearRecoveryCache();testPersistentRecovery=false;return good;
}
#endif

#ifdef TADR_MODEL_TEST
#include "../../tools/model-recovery-r46-checks.inl"
#endif
