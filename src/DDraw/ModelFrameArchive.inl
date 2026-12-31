// Owned diagnostic scene archive. No engine addresses, handles or executable code.
// Included in HardwareFrameBridge's private namespace after the owned types.
constexpr unsigned ArchiveLimit=256u*1024*1024,ArchiveNull=~0u;
struct ArchiveInput {std::shared_ptr<const Sprite> sprite;std::vector<BYTE> encoding;bool compressed=false;};
struct ArchiveMeta {unsigned width=0,height=0;double score=0;std::vector<ArchiveInput> sources;};
unsigned ArchiveHash(const BYTE* bytes,size_t count)
{unsigned hash=2166136261u;for(size_t i=0;i<count;++i){hash^=bytes[i];hash*=16777619u;}return hash;}
struct ArchiveWriter
{
    FILE* file=nullptr;std::string path;size_t size=0;unsigned hash=2166136261u;bool finished=false;
    explicit ArchiveWriter(const char* temporary):path(temporary){if(fopen_s(&file,temporary,"wb") || !file)throw 1;}
    ~ArchiveWriter(){if(file)fclose(file);if(!finished)DeleteFileA(path.c_str());}
    bool Finish(){bool good=fwrite(&hash,1,4,file)==4;if(fclose(file))good=false;file=nullptr;finished=good;return good;}
    template<class T>void Value(const T& value)
    {static_assert(std::is_trivially_copyable<T>::value && !std::is_pointer<T>::value,"archive values only");Data(&value,sizeof(value));}
    void Data(const void* data,size_t count)
    {if(count>ArchiveLimit-4-size)throw 1;const BYTE* first=static_cast<const BYTE*>(data);if(count && fwrite(data,1,count,file)!=count)throw 1;for(size_t i=0;i<count;++i){hash^=first[i];hash*=16777619u;}size+=count;}
    void Blob(const std::vector<BYTE>& data){Value(static_cast<unsigned>(data.size()));Data(data.data(),data.size());}
    void Mask(const OwnershipMask& mask,unsigned width,unsigned height)
    {
        unsigned encoding=mask.Compact()?1:mask.Packed()?2:0;Value(encoding);
        if(encoding==1){Value(mask.Bounds());return;}
        if(!encoding){Blob(static_cast<const std::vector<BYTE>&>(mask));return;}
        unsigned stride=(width+7)/8;Value(stride*height);std::vector<BYTE> row(stride);
        for(unsigned y=0;y<height;++y){mask.CopyPackedRow(row.data(),y,0,width,width);Data(row.data(),row.size());}
    }
    void Flag(bool value){Value(static_cast<unsigned>(value));}
    void Sample(const UnitPose::Sample& sample)
    {
        Value(sample.tick);Value(sample.tickStart);Value(sample.body);Value(static_cast<unsigned>(sample.pieces.size()));
        for(const auto& p:sample.pieces){Value(p.move);Value(p.turn);Value(p.flags);}
    }
};
bool WriteSceneArchive(const char* path,const WorldFrame& frame,const ArchiveMeta& meta,bool includeSources=true)
{
    try
    {
        if(!frame.backgroundPrepared || !frame.unit || !frame.width || !frame.height)return false;
        std::vector<const HardwareFrameBridge::Unit*> units;std::map<const HardwareFrameBridge::Unit*,unsigned> unitIds;
        std::vector<const GpuModels::Instance*> instances;std::map<const GpuModels::Instance*,unsigned> instanceIds;
        std::vector<const GpuModels::Mesh*> meshes;std::map<const GpuModels::Mesh*,unsigned> meshIds;
        std::vector<const Sprite*> sprites;std::map<const Sprite*,unsigned> spriteIds;
        std::vector<const std::vector<BYTE>*> buffers;std::map<const std::vector<BYTE>*,unsigned> bufferIds;
        auto collect=[&](auto&& self,const HardwareFrameBridge::Unit* u,unsigned depth)->void
        {
            if(!u || depth>=16)throw 1;if(unitIds.count(u))return;
            unitIds[u]=static_cast<unsigned>(units.size());units.push_back(u);
            if(!u->skinned || !u->skinned->mesh)throw 1;
            const auto* instance=u->skinned.get();
            if(!instanceIds.count(instance)){instanceIds[instance]=static_cast<unsigned>(instances.size());instances.push_back(instance);}
            const auto* mesh=instance->mesh.get();
            if(!meshIds.count(mesh)){meshIds[mesh]=static_cast<unsigned>(meshes.size());meshes.push_back(mesh);}
            if(u->blend && !bufferIds.count(u->blend.get())){bufferIds[u->blend.get()]=static_cast<unsigned>(buffers.size());buffers.push_back(u->blend.get());}
            for(const auto& child:u->attached)self(self,child.unit.get(),depth+1);
        };
        size_t count=frame.layers.empty()?1:frame.layers.size();
        for(size_t i=0;i<count;++i)
        {
            const auto& layer=frame.layers.empty()?static_cast<const Layer&>(frame):frame.layers[i];collect(collect,layer.unit.get(),0);
            if(layer.sprite && !spriteIds.count(layer.sprite.get())){spriteIds[layer.sprite.get()]=static_cast<unsigned>(sprites.size());sprites.push_back(layer.sprite.get());}
        }
        if(count>MaxWorldLayers || units.size()>MaxWorldLayers || meshes.size()>4096 || instances.size()>MaxWorldLayers || sprites.size()>4096 || buffers.size()>4096)throw 1;
        std::string temporary=std::string(path)+".tmp";ArchiveWriter out(temporary.c_str());out.Data("TDRSCN01",8);out.Value(4u);out.Value(frame.width);out.Value(frame.height);out.Value(meta.width);out.Value(meta.height);
        out.Value(frame.frame);out.Value(frame.subjects);out.Value(meta.score);out.Flag(frame.backgroundPrepared);out.Value(frame.visualClock);out.Value(frame.visualFrequency);
        for(size_t n:{meshes.size(),instances.size(),units.size(),sprites.size(),buffers.size(),count,frame.recoveryOps.size()})out.Value(static_cast<unsigned>(n));
        out.Blob(frame.indices);
        for(const auto* buffer:buffers)out.Blob(*buffer);
        for(const auto* mesh:meshes)
        {
            out.Value(mesh->skeleton.base);out.Value(static_cast<unsigned>(mesh->skeleton.joints.size()));
            for(const auto& joint:mesh->skeleton.joints){out.Value(joint.parent);out.Value(joint.offset);}
            out.Value(static_cast<unsigned>(mesh->vertices.size()+mesh->animTemplates.size()));
            if(!mesh->vertices.empty())out.Data(mesh->vertices.data(),mesh->vertices.size()*sizeof(GpuModels::Vertex));
            if(!mesh->animTemplates.empty())out.Data(mesh->animTemplates.data(),mesh->animTemplates.size()*sizeof(GpuModels::Vertex));
            out.Value(static_cast<unsigned>(mesh->pieceRadius.size()));out.Data(mesh->pieceRadius.data(),mesh->pieceRadius.size()*sizeof(float));
            out.Value(mesh->atlasWidth);out.Value(mesh->atlasHeight);out.Blob(mesh->atlas);
        }
        for(const auto* instance:instances)
        {
            out.Value(meshIds.at(instance->mesh.get()));out.Sample(instance->current);out.Flag(!!instance->previous);if(instance->previous)out.Sample(*instance->previous);
            out.Flag(instance->smooth);out.Flag(instance->lit);out.Flag(instance->shadow);out.Value(instance->sun);out.Value(instance->shadeScale);out.Value(instance->zeroShade);
            out.Flag(instance->constructing);out.Value(instance->nanoThreshold);out.Value(instance->wireIndex);out.Value(instance->nanoColors);
            out.Value(instance->waterCut);out.Value(instance->digCut);out.Value(instance->waterMode);out.Blob(instance->water);
            out.Flag(!!instance->motion);if(instance->motion)
            {
                const auto& m=*instance->motion;for(float v:{m.x,m.y,m.shadowY,m.dx,m.dy,m.shadowDy})out.Value(v);
                out.Value(m.start);out.Value(m.span);out.Flag(m.interpolate);out.Flag(m.shadowInterpolate);
                for(int v:{m.anchorX,m.anchorY,m.shadowAnchorY,m.orderZ,m.orderHeight})out.Value(v);out.Value(m.orderId);out.Flag(m.displayGrid);out.Flag(m.aircraft);
            }
        }
        for(const auto* u:units)
        {
            out.Value(instanceIds.at(u->skinned.get()));
            for(unsigned n:{u->width,u->height,u->rasterScale,u->rasterScaleY,u->sourceWidth,u->sourceHeight})out.Value(n);
            for(int n:{u->sourceHotX,u->sourceHotY,u->hotX,u->hotY})out.Value(n);
            for(float n:{u->heightBias,u->textureDetail,u->sharpen,u->opacity})out.Value(n);
            out.Flag(u->stockSurfaces);out.Flag(u->hasHeight);out.Value(u->key);out.Data(u->palette,sizeof(u->palette));
            out.Value(u->blend?bufferIds.at(u->blend.get()):ArchiveNull);out.Blob(u->Shade());out.Blob(u->stockRGBA);
            out.Value(static_cast<unsigned>(u->attached.size()));for(const auto& child:u->attached){out.Value(unitIds.at(child.unit.get()));out.Value(child.offset);}
        }
        for(const auto* sprite:sprites)
        {
            if(!PrepareSpritePixels(*sprite))return false;
            out.Value(sprite->width);out.Value(sprite->height);out.Value(sprite->key);out.Value(sprite->visible);out.Value(sprite->lightVisible);out.Blob(sprite->pixels);
            const SpriteSource* source=nullptr;if(includeSources)for(const auto& item:g_spriteSources)if(item.second.compressed && item.second.sprite.lock().get()==sprite){source=&item.second;break;}
            out.Flag(source!=nullptr);if(source)out.Blob(source->encoding);else out.Blob({});
        }
        for(size_t i=0;i<count;++i)
        {
            const auto& layer=frame.layers.empty()?static_cast<const Layer&>(frame):frame.layers[i];
            out.Value(unitIds.at(layer.unit.get()));out.Value(layer.sprite?spriteIds.at(layer.sprite.get()):ArchiveNull);out.Value(layer.rect);
            unsigned flags=(layer.draw?1:0)|(layer.counted?2:0)|(layer.cpuSkipped?4:0)|(layer.preview?8:0)|(layer.effect?16:0);out.Value(flags);
            for(int n:{layer.nano,layer.spriteMode,layer.lineColor,layer.lineX0,layer.lineY0,layer.lineX1,layer.lineY1})out.Value(n);
            out.Value(layer.lineFractions);
            out.Value(static_cast<unsigned>(layer.nanoPoints.size()));for(const auto& p:layer.nanoPoints){out.Value(p.x);out.Value(p.y);out.Value(p.bits);out.Value(p.color);}
            out.Mask(layer.mask,layer.unit->width,layer.unit->height);bool source=layer.preview || layer.lineColor>=0 || !layer.nanoPoints.empty();out.Blob(source?layer.softwarePixels:std::vector<BYTE>());out.Blob(source?layer.softwareMask:std::vector<BYTE>());
        }
        for(const auto& op:frame.recoveryOps){out.Value(op.layer);out.Value(op.overlay);out.Value(op.bounds);}
        bool good=out.Finish();if(good)good=MoveFileExA(temporary.c_str(),path,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)!=0;
        if(!good)DeleteFileA(temporary.c_str());return good;
    }
    catch(...){return false;}
}
#ifdef TADR_MODEL_TEST
struct ArchiveReader
{
    std::vector<BYTE> bytes;size_t at=0;
    explicit ArchiveReader(const char* path)
    {
        FILE* file=nullptr;if(fopen_s(&file,path,"rb") || !file)throw 1;
        if(fseek(file,0,SEEK_END)){fclose(file);throw 1;}long size=ftell(file);
        if(size<80 || static_cast<unsigned>(size)>ArchiveLimit || fseek(file,0,SEEK_SET)){fclose(file);throw 1;}
        bytes.resize(size);bool good=fread(bytes.data(),1,bytes.size(),file)==bytes.size();fclose(file);if(!good)throw 1;
        unsigned expected=0;memcpy(&expected,bytes.data()+bytes.size()-4,4);if(ArchiveHash(bytes.data(),bytes.size()-4)!=expected)throw 1;bytes.resize(bytes.size()-4);
    }
    void Data(void* output,size_t size){if(size>bytes.size()-at)throw 1;if(size)memcpy(output,bytes.data()+at,size);at+=size;}
    template<class T>T Value(){T value;Data(&value,sizeof(value));return value;}
    unsigned Count(unsigned cap){unsigned n=Value<unsigned>();if(n>cap){printf("ARCHIVE-COUNT offset=%u value=%u cap=%u\n",static_cast<unsigned>(at-4),n,cap);throw 1;}return n;}
    bool Flag(){return Count(1)!=0;}
    std::vector<BYTE> Blob(unsigned cap){unsigned n=Count(cap);if(n>bytes.size()-at)throw 1;std::vector<BYTE> out(n);Data(out.data(),n);return out;}
    UnitPose::Sample Sample()
    {
        UnitPose::Sample s;s.tick=Value<uint32_t>();s.tickStart=Value<int64_t>();s.body=Value<std::array<uint16_t,3>>();
        s.pieces.resize(Count(256));for(auto& p:s.pieces){p.move=Value<std::array<int32_t,3>>();p.turn=Value<std::array<uint16_t,3>>();p.flags=Value<uint8_t>();}return s;
    }
};
bool ReadSceneArchive(const char* path,WorldFrame& frame,ArchiveMeta& meta)
{
    try
    {
        ArchiveReader in(path);char magic[8];in.Data(magic,8);unsigned archiveVersion=in.Value<unsigned>();if(memcmp(magic,"TDRSCN01",8) || archiveVersion<1 || archiveVersion>4)throw __LINE__;
        WorldFrame f;f.width=in.Count(8192);f.height=in.Count(8192);meta.width=in.Count(8192);meta.height=in.Count(8192);
        f.frame=in.Value<unsigned>();f.subjects=in.Count(65535);meta.score=in.Value<double>();f.backgroundPrepared=in.Flag();
        if(archiveVersion>=3){f.visualClock=in.Value<int64_t>();f.visualFrequency=in.Value<int64_t>();if(f.visualClock<0 || f.visualFrequency<0 || f.visualFrequency>1000000000000ll)throw __LINE__;}
        if(!f.width || !f.height || !meta.width || !meta.height || !f.backgroundPrepared || !std::isfinite(meta.score))throw __LINE__;
        unsigned meshCount=in.Count(4096),instanceCount=in.Count(MaxWorldLayers),unitCount=in.Count(MaxWorldLayers),spriteCount=in.Count(4096),bufferCount=in.Count(4096),layerCount=in.Count(MaxWorldLayers),opCount=in.Count(65536);
        f.indices=in.Blob(64*1024*1024);if(f.indices.size()!=static_cast<size_t>(f.width)*f.height || !layerCount)throw __LINE__;
        std::vector<std::shared_ptr<const std::vector<BYTE>>> buffers;for(unsigned i=0;i<bufferCount;++i)buffers.push_back(std::make_shared<const std::vector<BYTE>>(in.Blob(65536)));
        std::vector<std::shared_ptr<const GpuModels::Mesh>> meshes;
        for(unsigned n=0;n<meshCount;++n)
        {
            auto mesh=std::make_shared<GpuModels::Mesh>();mesh->skeleton.base=in.Count(255);mesh->skeleton.joints.resize(in.Count(256));
            for(auto& joint:mesh->skeleton.joints){joint.parent=in.Value<int>();joint.offset=in.Value<std::array<int32_t,3>>();}
            unsigned count=in.Count(262144);if(static_cast<size_t>(count)*sizeof(GpuModels::Vertex)>in.bytes.size()-in.at)throw __LINE__;mesh->vertices.resize(count);in.Data(mesh->vertices.data(),count*sizeof(GpuModels::Vertex));
            mesh->pieceRadius.resize(in.Count(256));in.Data(mesh->pieceRadius.data(),mesh->pieceRadius.size()*sizeof(float));
            mesh->atlasWidth=in.Count(2048);mesh->atlasHeight=in.Count(8192);mesh->atlas=in.Blob(16*1024*1024);meshes.push_back(mesh);
        }
        std::vector<std::shared_ptr<const GpuModels::Instance>> instances;
        for(unsigned n=0;n<instanceCount;++n)
        {
            auto instance=std::make_shared<GpuModels::Instance>();unsigned mesh=in.Value<unsigned>();if(mesh>=meshes.size())throw __LINE__;instance->mesh=meshes[mesh];
            instance->current=in.Sample();if(in.Flag())instance->previous=std::make_shared<const UnitPose::Sample>(in.Sample());
            instance->smooth=in.Flag();instance->lit=in.Flag();instance->shadow=in.Flag();instance->sun=in.Value<UnitPose::Vec3>();instance->shadeScale=in.Value<float>();instance->zeroShade=in.Value<float>();
            instance->constructing=in.Flag();instance->nanoThreshold=in.Value<float>();instance->wireIndex=in.Value<float>();instance->nanoColors=in.Value<std::array<float,3>>();
            instance->waterCut=in.Value<float>();instance->digCut=in.Value<float>();instance->waterMode=in.Value<int>();instance->water=in.Blob(256);
            if(archiveVersion>=3 && in.Flag())
            {
                auto motion=std::make_shared<VisualMotion::Track>();float* values[]={&motion->x,&motion->y,&motion->shadowY,&motion->dx,&motion->dy,&motion->shadowDy};
                for(auto value:values){*value=in.Value<float>();if(!std::isfinite(*value) || fabsf(*value)>128)throw __LINE__;}
                motion->start=in.Value<int64_t>();motion->span=in.Value<int64_t>();motion->interpolate=in.Flag();motion->shadowInterpolate=in.Flag();
                if(archiveVersion>=4)
                {
                    int* fields[]={&motion->anchorX,&motion->anchorY,&motion->shadowAnchorY,&motion->orderZ,&motion->orderHeight};
                    for(auto value:fields){*value=in.Value<int>();if(*value< -131072 || *value>131072)throw __LINE__;}
                    motion->orderId=in.Count(65535);motion->displayGrid=in.Flag();motion->aircraft=in.Flag();
                }
                if(motion->start<0 || motion->span<0)throw __LINE__;
                auto body=VisualMotion::Offset(*motion,f.visualClock,f.visualFrequency),shadow=VisualMotion::Offset(*motion,f.visualClock,f.visualFrequency,true);
                motion->x=body.x;motion->y=body.y;motion->shadowY=shadow.y;motion->interpolate=motion->shadowInterpolate=false;instance->motion=motion;
            }
            // Freeze current COB pose for reproducible image/timing comparisons.
            // This is an owned render workload, not an engine/replay simulation.
            instance->smooth=false;instance->previous.reset();if(!GpuModels::Valid(*instance))throw __LINE__;instances.push_back(instance);
        }
        struct Pending {unsigned id;UnitPose::Vec3 offset;};std::vector<std::vector<Pending>> children(unitCount);
        std::vector<std::shared_ptr<HardwareFrameBridge::Unit>> units;
        for(unsigned n=0;n<unitCount;++n)
        {
            auto u=std::make_shared<HardwareFrameBridge::Unit>();unsigned instance=in.Value<unsigned>();if(instance>=instances.size())throw __LINE__;u->skinned=instances[instance];
            unsigned* sizes[]={&u->width,&u->height,&u->rasterScale,&u->rasterScaleY,&u->sourceWidth,&u->sourceHeight};for(auto size:sizes)*size=in.Count(2048);
            int* hot[]={&u->sourceHotX,&u->sourceHotY,&u->hotX,&u->hotY};for(auto value:hot){*value=in.Value<int>();if(*value< -16384 || *value>16384)throw __LINE__;}
            float* values[]={&u->heightBias,&u->textureDetail,&u->sharpen,&u->opacity};for(auto value:values){*value=in.Value<float>();if(!std::isfinite(*value))throw __LINE__;}
            u->stockSurfaces=in.Flag();u->hasHeight=in.Flag();u->key=in.Value<BYTE>();in.Data(u->palette,sizeof(u->palette));
            unsigned blend=in.Value<unsigned>();if(blend!=ArchiveNull){if(blend>=buffers.size())throw __LINE__;u->blend=buffers[blend];}
            auto shade=in.Blob(8192);
            if(!shade.empty())u->shade=std::make_shared<const std::vector<BYTE>>(std::move(shade));
            u->stockRGBA=in.Blob(16*1024*1024);
            if(!u->width || !u->height || (u->rasterScale!=1 && u->rasterScale!=2 && u->rasterScale!=4) ||
                (u->rasterScaleY && u->rasterScaleY!=u->rasterScale && u->rasterScaleY*2!=u->rasterScale) || u->opacity<=0 || u->opacity>1 ||
                (u->opacity<1 && (!u->blend || u->blend->size()!=65536)))throw __LINE__;
            unsigned count=in.Count(16);for(unsigned j=0;j<count;++j){Pending child;child.id=in.Value<unsigned>();child.offset=in.Value<UnitPose::Vec3>();if(child.id>=unitCount || !std::isfinite(child.offset.x) || !std::isfinite(child.offset.y) || !std::isfinite(child.offset.z))throw __LINE__;children[n].push_back(child);}units.push_back(u);
        }
        std::vector<BYTE> active(unitCount,0);std::vector<unsigned> heights(unitCount,0);
        auto check=[&](auto&& self,unsigned n,unsigned depth)->unsigned{if(depth>=16 || active[n])throw __LINE__;if(heights[n]){if(depth+heights[n]>16)throw __LINE__;return heights[n];}active[n]=1;unsigned height=1;for(const auto& child:children[n])height=(std::max)(height,1+self(self,child.id,depth+1));active[n]=0;if(height>16)throw __LINE__;return heights[n]=height;};
        for(unsigned n=0;n<unitCount;++n)check(check,n,0);
        for(unsigned n=0;n<unitCount;++n)for(const auto& child:children[n])units[n]->attached.push_back({units[child.id],child.offset});
        std::vector<std::shared_ptr<const Sprite>> sprites;
        for(unsigned n=0;n<spriteCount;++n)
        {
            auto sprite=std::make_shared<Sprite>();sprite->width=in.Count(2048);sprite->height=in.Count(2048);sprite->key=in.Value<BYTE>();sprite->visible=in.Value<RECT>();sprite->lightVisible=in.Value<RECT>();sprite->pixels=in.Blob(4*1024*1024);
            if(!sprite->width || !sprite->height || sprite->pixels.size()!=static_cast<size_t>(sprite->width)*sprite->height)throw __LINE__;
            for(const RECT& crop:{sprite->visible,sprite->lightVisible})if(crop.left<0 || crop.top<0 || crop.left>crop.right || crop.top>crop.bottom || crop.right>static_cast<LONG>(sprite->width) || crop.bottom>static_cast<LONG>(sprite->height))throw __LINE__;
            ArchiveInput source;source.sprite=sprite;source.compressed=in.Flag();source.encoding=in.Blob(16*1024*1024);
            if(source.compressed){size_t at=0;for(unsigned row=0;row<sprite->height;++row){if(source.encoding.size()-at<2)throw __LINE__;WORD length=0;memcpy(&length,source.encoding.data()+at,2);at+=2;if(length>sprite->width*3+2 || length>source.encoding.size()-at)throw __LINE__;at+=length;}if(at!=source.encoding.size())throw __LINE__;std::vector<BYTE> decoded(sprite->pixels.size());if(!DecodeSprite(source.encoding.data(),sprite->width,sprite->height,sprite->key,true,decoded.data()) || decoded!=sprite->pixels)throw __LINE__;}
            else if(!source.encoding.empty())throw __LINE__;
            meta.sources.push_back(std::move(source));sprites.push_back(sprite);
        }
        size_t layerBytes=0;
        for(unsigned n=0;n<layerCount;++n)
        {
            Layer layer;unsigned unit=in.Value<unsigned>(),sprite=in.Value<unsigned>();if(unit>=units.size() || (sprite!=ArchiveNull && sprite>=sprites.size()))throw __LINE__;
            layer.unit=units[unit];if(sprite!=ArchiveNull)layer.sprite=sprites[sprite];layer.rect=in.Value<RECT>();unsigned flags=in.Count(31);layer.draw=(flags&1)!=0;layer.counted=(flags&2)!=0;layer.cpuSkipped=(flags&4)!=0;layer.preview=(flags&8)!=0;layer.effect=(flags&16)!=0;
            int* values[]={&layer.nano,&layer.spriteMode,&layer.lineColor,&layer.lineX0,&layer.lineY0,&layer.lineX1,&layer.lineY1};for(auto value:values)*value=in.Value<int>();
            if(archiveVersion>=4){layer.lineFractions=in.Value<std::array<float,4>>();for(float value:layer.lineFractions)if(!std::isfinite(value) || fabsf(value)>3)throw __LINE__;}
            if(archiveVersion>=2){unsigned points=in.Count(262144);layer.nanoPoints.reserve(points);for(unsigned k=0;k<points;++k){NanoPoint p;p.x=in.Value<int>();p.y=in.Value<int>();p.bits=in.Value<BYTE>();p.color=in.Value<BYTE>();if(p.x< -1 || p.y< -1 || p.x>=static_cast<int>(layer.unit->width) || p.y>=static_cast<int>(layer.unit->height) || p.bits>15 || layer.nano<0)throw __LINE__;layer.nanoPoints.push_back(p);}}
            if(layer.nano< -1 || layer.nano>255 || layer.lineColor< -1 || layer.lineColor>255 || layer.spriteMode<0 || layer.spriteMode>2 ||
                layer.rect.left< -32768 || layer.rect.top< -32768 || layer.rect.right>32768 || layer.rect.bottom>32768 ||
                layer.rect.right-layer.rect.left!=static_cast<LONG>(layer.unit->width) || layer.rect.bottom-layer.rect.top!=static_cast<LONG>(layer.unit->height))throw __LINE__;
            for(int coordinate:{layer.lineX0,layer.lineY0,layer.lineX1,layer.lineY1})if(coordinate< -32768 || coordinate>32768)throw __LINE__;
            size_t area=static_cast<size_t>(layer.unit->width)*layer.unit->height;unsigned maskEncoding=archiveVersion>=4?in.Count(2):0;
            if(maskEncoding==1){RECT rect=in.Value<RECT>();if(rect.left<0 || rect.top<0 || rect.left>rect.right || rect.top>rect.bottom || rect.right>static_cast<LONG>(layer.unit->width) || rect.bottom>static_cast<LONG>(layer.unit->height))throw __LINE__;layer.mask.SetRect(layer.unit->width,layer.unit->height,rect);}
            else if(maskEncoding==2){if(!layer.mask.LoadPacked(layer.unit->width,layer.unit->height,in.Blob(4*1024*1024)))throw __LINE__;}
            else layer.mask=in.Blob(4*1024*1024);
            if(layer.mask.size()!=area)throw __LINE__;
            layer.softwarePixels=in.Blob(4*1024*1024);layer.softwareMask=in.Blob(4*1024*1024);
            const bool requireSource=layer.preview || !layer.nanoPoints.empty(),optionalSource=layer.lineColor>=0;
            const bool emptySource=layer.softwarePixels.empty() && layer.softwareMask.empty();
            const bool fullSource=layer.softwarePixels.size()==area && layer.softwareMask.size()==area;
            if(requireSource?!fullSource:(optionalSource?(!emptySource && !fullSource):!emptySource))throw __LINE__;
            size_t charge=archiveVersion>=4?(maskEncoding?NativeMaskCharge(layer.unit->width,layer.unit->height):area)+(fullSource?area*2:0)+(!layer.cpuSkipped?area:0):area*((requireSource || optionalSource)?4:2);
            if(layerBytes+charge>128*1024*1024)throw __LINE__;layerBytes+=charge;if(archiveVersion<4 || !layer.cpuSkipped)layer.background.assign(area,0);layer.identity=reinterpret_cast<const void*>(static_cast<uintptr_t>(n+1));layer.serial=(1ull<<61)+n;f.layers.push_back(std::move(layer));
        }
        for(unsigned n=0;n<opCount;++n){RecoveryOp op;op.layer=in.Count(layerCount-1);op.overlay=in.Count(1);op.bounds=in.Value<RECT>();if(op.bounds.left< -32768 || op.bounds.top< -32768 || op.bounds.right>32768 || op.bounds.bottom>32768 || op.bounds.left>op.bounds.right || op.bounds.top>op.bounds.bottom)throw __LINE__;op.copied=true;f.recoveryOps.push_back(op);}
        if(in.at!=in.bytes.size())throw __LINE__;static_cast<Layer&>(f)=f.layers.front();frame=std::move(f);return true;
    }
    catch(int line){printf("ARCHIVE-REJECT line=%d\n",line);return false;}
    catch(...){return false;}
}
// Apply only the production atlas-width change to existing owned test input.
// Original face coordinates, vertices, normals, palettes and poses are retained.
bool CompactSceneAtlases(WorldFrame& frame,size_t& before,size_t& after)
{
    try
    {
        std::map<const GpuModels::Mesh*,std::shared_ptr<const GpuModels::Mesh>> meshes;
        std::map<const GpuModels::Instance*,std::shared_ptr<const GpuModels::Instance>> instances;
        std::map<const HardwareFrameBridge::Unit*,std::shared_ptr<const HardwareFrameBridge::Unit>> units;
        auto clone=[&](auto&& self,const std::shared_ptr<const HardwareFrameBridge::Unit>& source,unsigned depth)->std::shared_ptr<const HardwareFrameBridge::Unit>
        {
            if(!source || depth>=16)throw 1;auto known=units.find(source.get());if(known!=units.end())return known->second;
            auto u=std::make_shared<HardwareFrameBridge::Unit>(*source);const auto& original=source->skinned;auto instance=instances.find(original.get());
            if(instance==instances.end())
            {
                const auto& m=original->mesh;auto found=meshes.find(m.get());
                if(found==meshes.end())
                {
                    auto compact=std::make_shared<GpuModels::Mesh>(*m);unsigned used=1;
                    for(const auto& vertex:m->vertices)if(vertex.textured>.5f)used=(std::max)(used,static_cast<unsigned>(ceilf(vertex.rx+vertex.rw)));
                    for(const auto& vertex:m->animTemplates)if(vertex.textured>.5f)used=(std::max)(used,static_cast<unsigned>(ceilf(vertex.rx+vertex.rw)));
                    for(const auto& af:m->animatedFaces)for(const auto& r:af.frames)used=(std::max)(used,static_cast<unsigned>(ceilf(r.rx+r.rw)));
                    unsigned width=1;while(width<used)width*=2;width=(std::min)(width,m->atlasWidth);before+=m->atlas.size();
                    compact->atlasWidth=width;compact->atlas.assign(static_cast<size_t>(width)*m->atlasHeight,0);
                    for(unsigned y=0;y<m->atlasHeight;++y)memcpy(compact->atlas.data()+static_cast<size_t>(y)*width,m->atlas.data()+static_cast<size_t>(y)*m->atlasWidth,width);
                    after+=compact->atlas.size();found=meshes.emplace(m.get(),compact).first;
                }
                auto value=std::make_shared<GpuModels::Instance>(*original);value->mesh=found->second;instance=instances.emplace(original.get(),value).first;
            }
            u->skinned=instance->second;for(auto& child:u->attached)child.unit=self(self,child.unit,depth+1);units.emplace(source.get(),u);return u;
        };
        frame.unit=clone(clone,frame.unit,0);for(auto& layer:frame.layers)layer.unit=clone(clone,layer.unit,0);return true;
    }
    catch(...){return false;}
}
#endif
