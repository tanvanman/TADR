// Bounds-only visits must not evict uploaded unit VBOs for streamed weapons.
// Weak owners retain no mesh/texture payload and reject reused object addresses.
struct RestBoundsEntry
{
    std::weak_ptr<const GpuModels::Mesh> owner;std::vector<Cached::Bounds> boxes;
    std::list<const GpuModels::Mesh*>::iterator age;size_t bytes=0;
};
std::map<const GpuModels::Mesh*,RestBoundsEntry> restBounds;
std::list<const GpuModels::Mesh*> boundsAge;size_t boundsBytes=0;
#ifdef TADR_MODEL_TEST
size_t boundsBudget=2*1024*1024;
#else
constexpr size_t boundsBudget=2*1024*1024;
#endif
void EraseBounds(std::map<const GpuModels::Mesh*,RestBoundsEntry>::iterator it)
{boundsBytes-=it->second.bytes;boundsAge.erase(it->second.age);restBounds.erase(it);}
const std::vector<Cached::Bounds>* RestBounds(const std::shared_ptr<const GpuModels::Mesh>& mesh)
{
    auto found=restBounds.find(mesh.get());
    if(found!=restBounds.end())
    {
        if(found->second.owner.lock()==mesh){boundsAge.splice(boundsAge.end(),boundsAge,found->second.age);return &found->second.boxes;}
        EraseBounds(found);
    }
    RestBoundsEntry entry;entry.owner=mesh;entry.boxes.resize(mesh->skeleton.joints.size());
    entry.bytes=sizeof(RestBoundsEntry)+6*sizeof(void*)+entry.boxes.size()*sizeof(Cached::Bounds);
    if(entry.bytes>boundsBudget)return nullptr;
    auto expand=[&](const std::vector<GpuModels::Vertex>& list)
    {
        for(const auto& vertex:list)
        {
            auto& box=entry.boxes[static_cast<unsigned>(vertex.piece)];const auto& p=vertex.position;
            if(!box.valid){box.minimum=box.maximum=p;box.valid=true;}
            else{box.minimum.x=(std::min)(box.minimum.x,p.x);box.minimum.y=(std::min)(box.minimum.y,p.y);box.minimum.z=(std::min)(box.minimum.z,p.z);box.maximum.x=(std::max)(box.maximum.x,p.x);box.maximum.y=(std::max)(box.maximum.y,p.y);box.maximum.z=(std::max)(box.maximum.z,p.z);}
        }
    };
    expand(mesh->vertices);
    expand(mesh->animTemplates);
    while(!restBounds.empty() && (restBounds.size()>=4096 || boundsBytes+entry.bytes>boundsBudget))EraseBounds(restBounds.find(boundsAge.front()));
    auto inserted=restBounds.emplace(mesh.get(),std::move(entry)).first;
    try{boundsAge.push_back(mesh.get());}catch(...){restBounds.erase(inserted);throw;}
    inserted->second.age=--boundsAge.end();boundsBytes+=inserted->second.bytes;return &inserted->second.boxes;
}
