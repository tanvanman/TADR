// Bounded immutable asset ownership. Keys are values from the current validated
// graph; neither the index nor either age list follows saved engine addresses.
ModelCapture::CaptureProfile captureProfile;
struct ProfileTimer
{
    LARGE_INTEGER start;uint64_t* total;
    explicit ProfileTimer(uint64_t& ticks):total(&ticks){QueryPerformanceCounter(&start);}
    ~ProfileTimer(){LARGE_INTEGER end;QueryPerformanceCounter(&end);*total+=end.QuadPart-start.QuadPart;}
};
#ifdef TADR_MODEL_TEST
bool legacyEffectTemplates=false;
bool legacyCapturePipeline=false;
bool legacyAssets=false,forceAssetHashCollision=false;unsigned assetFailurePoint=0;size_t testAssetBudget=64*1024*1024;
std::vector<Asset> legacyAssetRows;size_t legacyAssetBytes=0;
#endif
using AssetGroup=std::tuple<uintptr_t,BYTE,bool>;
AssetGroup GroupOf(const Asset& a){return AssetGroup(a.root,a.color,a.effect);}
size_t AssetBudget()
{
#ifdef TADR_MODEL_TEST
    return testAssetBudget;
#else
    return 64*1024*1024;
#endif
}
size_t AssetSize(const Asset& a)
{
    size_t animFaceBytes=a.mesh->animatedFaces.size()*sizeof(GpuModels::Mesh::AnimatedFace);
    for(const auto& af:a.mesh->animatedFaces)animFaceBytes+=af.frames.size()*sizeof(GpuModels::Mesh::AnimatedFace::FrameRect);
    return (a.mesh->vertices.size()+a.mesh->animTemplates.size())*sizeof(GpuModels::Vertex)+animFaceBytes+a.mesh->atlas.size()+a.stamp.size();
}
struct CachedAsset
{
    Asset value;uint64_t frame=0;uint64_t hash=0;size_t bytes=0;
    std::list<CachedAsset>::iterator self;
    std::list<CachedAsset*>::iterator groupAge,domainAge;
};
std::list<CachedAsset> assets;
std::map<AssetGroup,std::list<CachedAsset*>> assetGroups;
std::unordered_multimap<uint64_t,std::list<CachedAsset>::iterator> assetIndex;
std::array<std::list<CachedAsset*>,2> assetDomains;
size_t assetBytes=0;std::array<size_t,2> assetDomainBytes={};uint64_t assetFrame=0;bool assetFramePending=true;
#ifndef TADR_MODEL_TEST
static constexpr BYTE MaxFastAnimFaces=24;
struct FastAnimFace
{
    const void* face=nullptr;
    const void* expectedImage=nullptr;
    BYTE cachedPiece=0;
};
struct FastUnitEntry
{
    uintptr_t root=0;
    BYTE color=0;
    WORD count=0;
    unsigned base=0;
    std::array<uint64_t,4> cachedMask={};
    CachedAsset* cached=nullptr;
    uint64_t poseIdentity=0;
    BYTE animCount=0;
    FastAnimFace animFaces[MaxFastAnimFaces]={};
};
std::unordered_map<uint64_t,FastUnitEntry> fastUnitAssets;
void BeginAssetRequest();
inline void TouchFastAsset(CachedAsset* item)
{
    if(!item)return;
    BeginAssetRequest();
    if(item->frame==assetFrame)return;
    item->frame=assetFrame;
    assetDomains[0].splice(assetDomains[0].end(),assetDomains[0],item->domainAge);
    assets.splice(assets.end(),assets,item->self);
}
uint64_t FastUnitKey(uintptr_t root,BYTE color,WORD count,unsigned base,const std::array<uint64_t,4>& mask)
{
    uint64_t h=14695981039346656037ull;
    h^=root;h*=1099511628211ull;
    h^=(static_cast<uint64_t>(color)<<24)|(static_cast<uint64_t>(count)<<8)|static_cast<uint64_t>(base&255u);h*=1099511628211ull;
    for(uint64_t word:mask){h^=word;h*=1099511628211ull;}
    return h;
}
#endif
bool BatchedCapture()
{
#ifdef TADR_MODEL_TEST
    return !legacyAssets && !legacyCapturePipeline;
#else
    return true;
#endif
}
void BeginAssetRequest(){if(assetFramePending){++assetFrame;assetFramePending=false;}}
CachedAsset* BudgetVictim()
{
    bool protect=true;
    if(BatchedCapture() && !assetDomains[0].empty() && assetDomains[0].front()->frame+1<assetFrame)protect=false;
    return protect && !assetDomains[1].empty()?assetDomains[1].front():&assets.front();
}
uint64_t AssetHash(const AssetGroup& group,const std::vector<BYTE>& stamp)
{
#ifdef TADR_MODEL_TEST
    if(forceAssetHashCollision)return 7;
#endif
    uint64_t hash=14695981039346656037ull;size_t at=0;
    for(;at+4<=stamp.size();at+=4){DWORD word;memcpy(&word,stamp.data()+at,4);hash^=word;hash*=1099511628211ull;}
    for(;at<stamp.size();++at){hash^=stamp[at];hash*=1099511628211ull;}
    hash^=std::get<0>(group);hash*=1099511628211ull;hash^=std::get<1>(group);hash*=1099511628211ull;hash^=static_cast<uint64_t>(std::get<2>(group)?1u:0u);return hash;
}
// Evicted immutable geometry may still be owned by an in-flight frame or GPU
// geometry cache. Keep bounded weak identities so a cache miss can reuse it.
struct WeakAsset {AssetGroup group;uint64_t hash=0,poseIdentity=0;std::vector<BYTE> stamp;std::weak_ptr<const GpuModels::Mesh> mesh;size_t bytes=0;};
std::list<WeakAsset> weakAssets;
std::unordered_multimap<uint64_t,std::list<WeakAsset>::iterator> weakAssetIndex;
size_t weakAssetBytes=0;uint64_t weakAssetHits=0;
void EraseWeakAsset(std::list<WeakAsset>::iterator it)
{
    auto range=weakAssetIndex.equal_range(it->hash);for(auto p=range.first;p!=range.second;++p)if(p->second==it){weakAssetIndex.erase(p);break;}
    weakAssetBytes-=it->bytes;weakAssets.erase(it);
}
void KeepWeakAsset(const CachedAsset& old)
{
    if(!BatchedCapture() || old.value.mesh.use_count()<2)return;
    try
    {
        WeakAsset row;row.group=GroupOf(old.value);row.hash=old.hash;row.poseIdentity=old.value.poseIdentity;row.stamp=old.value.stamp;row.mesh=old.value.mesh;row.bytes=sizeof(row)+row.stamp.capacity()+64;
        if(row.bytes>4*1024*1024)return;
        while(!weakAssets.empty() && (weakAssets.size()>=4096 || weakAssetBytes+row.bytes>4*1024*1024))EraseWeakAsset(weakAssets.begin());
        weakAssets.push_back(std::move(row));auto inserted=--weakAssets.end();
        try{weakAssetIndex.emplace(inserted->hash,inserted);}catch(...){weakAssets.erase(inserted);return;}
        weakAssetBytes+=inserted->bytes;
    }catch(...){/* Optional reuse must not fail capture. */}
}
CachedAsset* RememberAssetCached(Asset&& a);
const Asset* RememberAsset(Asset&& a);
CachedAsset* FindAssetCached(const AssetGroup& group,const std::vector<BYTE>& stamp)
{
    ProfileTimer timer(captureProfile.lookupTicks);BeginAssetRequest();++captureProfile.requests;
    auto range=assetIndex.equal_range(AssetHash(group,stamp));
    for(auto item=range.first;item!=range.second;++item)
    {
        auto it=item->second;++captureProfile.comparisons;
        if(GroupOf(it->value)!=group || it->value.stamp!=stamp)continue;
        auto& age=assetGroups.find(group)->second;age.splice(age.end(),age,it->groupAge);auto& domain=assetDomains[it->value.effect?1:0];domain.splice(domain.end(),domain,it->domainAge);assets.splice(assets.end(),assets,it);
        it->frame=assetFrame;++captureProfile.hits;return &*it;
    }
    if(!BatchedCapture()){++captureProfile.misses;return nullptr;}
    auto weakRange=weakAssetIndex.equal_range(AssetHash(group,stamp));
    for(auto item=weakRange.first;item!=weakRange.second;++item)
    {
        auto it=item->second;++captureProfile.comparisons;if(it->group!=group || it->stamp!=stamp)continue;
        auto mesh=it->mesh.lock();if(!mesh){EraseWeakAsset(it);break;}
        Asset restored;restored.mesh=std::move(mesh);restored.root=std::get<0>(group);restored.color=std::get<1>(group);restored.effect=std::get<2>(group);restored.poseIdentity=it->poseIdentity;restored.stamp=it->stamp;
        EraseWeakAsset(it);CachedAsset* result=RememberAssetCached(std::move(restored));if(result){++captureProfile.hits;++captureProfile.rescues;++weakAssetHits;return result;}break;
    }
    ++captureProfile.misses;return nullptr;
}
const Asset* FindAsset(const AssetGroup& group,const std::vector<BYTE>& stamp)
{
#ifdef TADR_MODEL_TEST
    if(legacyAssets)
    {
        ProfileTimer timer(captureProfile.lookupTicks);BeginAssetRequest();++captureProfile.requests;
        for(auto& a:legacyAssetRows){++captureProfile.comparisons;if(GroupOf(a)==group && a.stamp==stamp){++captureProfile.hits;a.seen=++assetClock;return &a;}}
        ++captureProfile.misses;return nullptr;
    }
#endif
    CachedAsset* found=FindAssetCached(group,stamp);
    return found?&found->value:nullptr;
}
void EraseAsset(CachedAsset* value)
{
#ifndef TADR_MODEL_TEST
    if(!value->value.effect)
    {
        for(auto it=fastUnitAssets.begin();it!=fastUnitAssets.end();)
        {
            if(it->second.cached==value)it=fastUnitAssets.erase(it);
            else ++it;
        }
    }
#endif
    auto range=assetIndex.equal_range(value->hash);auto entry=range.first;
    while(entry!=range.second && &*entry->second!=value)++entry;
    if(entry==range.second)throw 1;
    KeepWeakAsset(*value);
    auto group=assetGroups.find(GroupOf(value->value));group->second.erase(value->groupAge);
    if(group->second.empty())assetGroups.erase(group);
    assetDomains[value->value.effect?1:0].erase(value->domainAge);
    assetDomainBytes[value->value.effect?1:0]-=value->bytes;assetBytes-=value->bytes;auto row=entry->second;assetIndex.erase(entry);assets.erase(row);++captureProfile.evictions;
}
CachedAsset* RememberAssetCached(Asset&& a)
{
    BeginAssetRequest();size_t bytes=AssetSize(a);if(bytes>AssetBudget())return nullptr;auto group=GroupOf(a);
    for(;;)
    {
        auto type=assetGroups.find(group);bool full=type!=assetGroups.end() && type->second.size()>=64;
        if(!full && assets.size()<4096 && assetBytes+bytes<=AssetBudget())break;
        if(assets.empty())return nullptr;EraseAsset(full?type->second.front():BudgetVictim());
    }
    CachedAsset row;row.frame=assetFrame;row.hash=AssetHash(group,a.stamp);row.bytes=bytes;row.value=std::move(a);assets.push_back(std::move(row));auto inserted=--assets.end();inserted->self=inserted;bool aged=false,domainAged=false;
    try
    {
#ifdef TADR_MODEL_TEST
        if(assetFailurePoint==1)throw std::bad_alloc();
#endif
        auto& age=assetGroups[group];age.push_back(&*inserted);inserted->groupAge=--age.end();aged=true;
#ifdef TADR_MODEL_TEST
        if(assetFailurePoint==2)throw std::bad_alloc();
#endif
        auto& domain=assetDomains[inserted->value.effect?1:0];domain.push_back(&*inserted);inserted->domainAge=--domain.end();domainAged=true;
#ifdef TADR_MODEL_TEST
        if(assetFailurePoint==3)throw std::bad_alloc();
#endif
        assetIndex.emplace(inserted->hash,inserted);assetBytes+=bytes;assetDomainBytes[inserted->value.effect?1:0]+=bytes;return &*inserted;
    }
    catch(...)
    {
        auto type=assetGroups.find(group);if(type!=assetGroups.end()){if(aged)type->second.erase(inserted->groupAge);if(type->second.empty())assetGroups.erase(type);}
        if(domainAged)assetDomains[inserted->value.effect?1:0].erase(inserted->domainAge);
        assets.erase(inserted);throw;
    }
}
const Asset* RememberAsset(Asset&& a)
{
#ifdef TADR_MODEL_TEST
    if(legacyAssets)
    {
        BeginAssetRequest();size_t bytes=AssetSize(a);if(bytes>AssetBudget())return nullptr;auto group=GroupOf(a);
        auto same=[&](const Asset& other){return GroupOf(other)==group;};
        while(legacyAssetRows.size()>=1024 || legacyAssetBytes+bytes>64*1024*1024 || std::count_if(legacyAssetRows.begin(),legacyAssetRows.end(),same)>=64)
        {
            bool full=std::count_if(legacyAssetRows.begin(),legacyAssetRows.end(),same)>=64;auto old=legacyAssetRows.end();
            for(auto it=legacyAssetRows.begin();it!=legacyAssetRows.end();++it)if((!full || same(*it)) && (old==legacyAssetRows.end() || it->seen<old->seen))old=it;
            if(old==legacyAssetRows.end())return nullptr;legacyAssetBytes-=AssetSize(*old);legacyAssetRows.erase(old);++captureProfile.evictions;
        }
        a.seen=++assetClock;legacyAssetBytes+=bytes;legacyAssetRows.push_back(std::move(a));return &legacyAssetRows.back();
    }
#endif
    CachedAsset* inserted=RememberAssetCached(std::move(a));
    return inserted?&inserted->value:nullptr;
}
void ClearAssets()
{
#ifndef TADR_MODEL_TEST
    fastUnitAssets.clear();
#endif
    weakAssetIndex.clear();weakAssets.clear();weakAssetBytes=0;weakAssetHits=0;
    assetIndex.clear();assetGroups.clear();for(auto& domain:assetDomains)domain.clear();assets.clear();assetBytes=0;assetDomainBytes={};assetFrame=0;assetFramePending=true;
#ifdef TADR_MODEL_TEST
    legacyAssetRows.clear();legacyAssetBytes=0;
#endif
}
// Current-call image membership. Exact pointer equality determines membership;
// the open index is only used after small lists outgrow their linear fast path.
#ifdef TADR_MODEL_TEST
bool legacyCaptureImages=false,forceCaptureImageCollision=false;unsigned captureImageThreshold=16;
#endif
struct CaptureImages
{
    std::vector<const Image*> values;std::vector<unsigned> slots;
    static size_t Hash(const Image* image)
    {
#ifdef TADR_MODEL_TEST
        if(forceCaptureImageCollision)return 0;
#endif
        uintptr_t key=reinterpret_cast<uintptr_t>(image);key>>=2;key^=key>>16;key*=0x7feb352du;key^=key>>15;return key;
    }
    size_t size()const{return values.size();}
    size_t Bytes()const{return values.capacity()*sizeof(const Image*)+slots.capacity()*sizeof(unsigned);}
    void clear(){values.clear();slots.clear();}
    bool Indexed()const
    {
#ifdef TADR_MODEL_TEST
        return !legacyCaptureImages && BatchedCapture();
#else
        return true;
#endif
    }
    size_t Find(const Image* image)const
    {
#ifdef TADR_MODEL_TEST
        if(legacyCaptureImages || !BatchedCapture())return std::find(values.begin(),values.end(),image)-values.begin();
#endif
        if(slots.empty()){for(size_t n=0;n<values.size();++n)if(values[n]==image)return n;return values.size();}
        size_t at=Hash(image)&(slots.size()-1);
        while(slots[at]){size_t index=slots[at]-1;if(values[index]==image)return index;at=(at+1)&(slots.size()-1);}
        return values.size();
    }
    void Add(const Image* image)
    {
        values.push_back(image);
#ifdef TADR_MODEL_TEST
        unsigned threshold=captureImageThreshold;
#else
        constexpr unsigned threshold=16;
#endif
        if(!Indexed() || values.size()<=threshold)return;
        if(slots.empty() || values.size()*2>slots.size())
        {
            size_t count=128;while(count<values.size()*2)count*=2;slots.assign(count,0);
            for(size_t n=0;n<values.size();++n){size_t at=Hash(values[n])&(count-1);while(slots[at])at=(at+1)&(count-1);slots[at]=static_cast<unsigned>(n+1);}
        }
        else{size_t at=Hash(image)&(slots.size()-1);while(slots[at])at=(at+1)&(slots.size()-1);slots[at]=static_cast<unsigned>(values.size());}
    }
};
struct OwnedCaptureFace {Face face;std::array<WORD,32> indices={};unsigned count=0;uint16_t sourceIndex=0;};
struct CaptureWorkspace
{
    std::vector<const Node*> addresses;std::vector<Node> nodes;
    CaptureImages images;std::vector<BYTE> stamp,pieces;std::vector<Face> sourceFaces;
    std::vector<int> raw;std::vector<UnitPose::Vec3> vertices,normals,polygon;
    std::vector<unsigned> counts,order;std::vector<OwnedCaptureFace> faces;std::vector<BYTE> tilePixels;
    size_t Bytes()const{return pieces.capacity()+sourceFaces.capacity()*sizeof(Face)+raw.capacity()*sizeof(int)+(vertices.capacity()+normals.capacity()+polygon.capacity())*sizeof(UnitPose::Vec3)+(counts.capacity()+order.capacity())*sizeof(unsigned)+faces.capacity()*sizeof(OwnedCaptureFace)+tilePixels.capacity()+addresses.capacity()*sizeof(const Node*)+nodes.capacity()*sizeof(Node)+images.Bytes()+stamp.capacity();}
    void Clear(){addresses.clear();nodes.clear();images.clear();stamp.clear();pieces.clear();sourceFaces.clear();raw.clear();vertices.clear();normals.clear();polygon.clear();counts.clear();order.clear();faces.clear();tilePixels.clear();}
};
std::array<CaptureWorkspace,17> captureWorkspaces;
std::array<bool,17> captureWorkspaceActive={};
std::array<uint64_t,17> captureWorkspaceAge={};uint64_t captureWorkspaceClock=0;
struct WorkspaceLease
{
    CaptureWorkspace local;CaptureWorkspace& value;unsigned slot;
    explicit WorkspaceLease(unsigned depth):value(
#ifdef TADR_MODEL_TEST
        legacyAssets?local:
#endif
        captureWorkspaces[depth]),slot(depth){value.Clear();if(&value!=&local)captureWorkspaceActive[slot]=true;}
    ~WorkspaceLease()
    {
        value.Clear();if(&value==&local)return;
        captureWorkspaceActive[slot]=false;captureWorkspaceAge[slot]=++captureWorkspaceClock;
        // Share the existing 17 * 128 KiB allowance. A large root capture can
        // reuse its buffers instead of throwing them away after every model.
        for(;;)
        {
            size_t bytes=0;unsigned victim=17;
            for(unsigned i=0;i<17;++i){bytes+=captureWorkspaces[i].Bytes();if(!captureWorkspaceActive[i] && captureWorkspaces[i].Bytes() && (victim==17 || captureWorkspaceAge[i]<captureWorkspaceAge[victim]))victim=i;}
            if(bytes<=17*128*1024 || victim==17)break;captureWorkspaces[victim]=CaptureWorkspace();
        }
    }
};
