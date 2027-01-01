// Runs on the display thread. All views borrow from the retained immutable
// WorldFrame or the plan's own storage until WorldRenderer records the frame.
struct NativeWorldPlan
{
    using Overlay=TDrawVulkan::Overlay;
    using Kind=TDrawVulkan::OverlayKind;
    struct Part {UnitPose::Result pose;std::vector<float> flags;};
    struct Tile {size_t layer,first,last;VkExtent2D size;};
    struct Blend
    {
        const std::vector<BYTE>* table;
        std::array<DWORD,256> palette;
        std::array<float,1024> rgba;
    };
    std::vector<Overlay> layers;
    std::vector<TDrawVulkan::ModelTileDraw> models;
    std::deque<Part> poses;
    size_t poseUsed=0;
    struct LastPose
    {
        bool valid=false;
        const GpuModels::Mesh* mesh=nullptr;
        uint64_t identity=0;
        uint32_t tick=0;
        std::array<WORD,3> body={};
        const UnitPose::Sample* previous=nullptr;
        bool smooth=false;
        size_t index=0;
    } lastPose;
    std::vector<uint8_t> packedMasks;
    std::vector<size_t> packedMaskLayerIdx;
    std::vector<size_t> packedMaskByteOffset;
    std::deque<Blend> blends;
    std::vector<Tile> tiles;
    std::vector<size_t> packOrder;
    std::vector<VkOffset2D> packLocations,packBest;
    std::vector<TDrawVulkan::WorldChunk> chunks;
    VkExtent2D atlas{};
    size_t maskBytes=0;
    size_t spriteBytes=0;
    std::unordered_set<const void*> seenSprites;
    const char* failure="unavailable";

    void Reset()
    {
        layers.clear();
        models.clear();
        poseUsed=0;
        lastPose={};
        packedMasks.clear();
        packedMaskLayerIdx.clear();
        packedMaskByteOffset.clear();
        blends.clear();
        tiles.clear();
        packOrder.clear();
        chunks.clear();
        atlas={};
        maskBytes=0;
        spriteBytes=0;
        seenSprites.clear();
        failure="unavailable";
    }

    static size_t Align4(size_t bytes){return (bytes+3u)&~size_t(3u);}

    void AccountSprite(const void* ptr,size_t bytes)
    {
        if(ptr && bytes && seenSprites.insert(ptr).second)
            spriteBytes+=Align4(bytes);
    }

    bool Fail(const char* reason){failure=reason;return false;}

    bool Mask(const Layer& layer,Overlay& out,size_t layerIndex)
    {
        const size_t area=size_t(out.width)*out.height;
        if(layer.mask.size()!=area)return Fail("ownership extent");
        if(!MaskHasZero(layer.mask)){out.maskMode=0;return true;}
        if(layer.mask.Compact())
        {
            const RECT& r=layer.mask.Bounds();
            out.maskMode=1;
            out.maskRect[0]=static_cast<uint32_t>((std::max)(0L,r.left));
            out.maskRect[1]=static_cast<uint32_t>((std::max)(0L,r.top));
            out.maskRect[2]=static_cast<uint32_t>((std::max)(0L,r.right));
            out.maskRect[3]=static_cast<uint32_t>((std::max)(0L,r.bottom));
            return true;
        }
        // Fast early-out before allocating packedMasks; the exact combined
        // OverlayPass 32 MB upload check (commands + palette + masks + sprites
        // + blend palettes) runs at the end of Build().
        constexpr size_t kMaxOwnershipMaskBytes=32*1024*1024;
        if(layer.mask.Packed())
        {
            const uint32_t rowBytes=(out.width+7)/8;
            const size_t bytes=size_t(rowBytes)*out.height;
            const size_t alignedBytes=Align4(bytes);
            if(alignedBytes>kMaxOwnershipMaskBytes-maskBytes)return Fail("ownership budget");
            maskBytes+=alignedBytes;
            const size_t base=packedMasks.size();
            packedMasks.resize(base+bytes);
            uint8_t* dst=packedMasks.data()+base;
            for(unsigned y=0;y<out.height;++y)
                layer.mask.CopyPackedRow(dst+size_t(y)*rowBytes,y,0,out.width,out.width);
            out.maskMode=2;
            out.maskRect[0]=rowBytes;
            packedMaskLayerIdx.push_back(layerIndex);
            packedMaskByteOffset.push_back(base);
            return true;
        }
        const size_t alignedArea=Align4(area);
        if(alignedArea>kMaxOwnershipMaskBytes-maskBytes)return Fail("ownership budget");
        maskBytes+=alignedArea;
        out.maskMode=3;
        out.mask=layer.mask.data();
        return true;
    }

    const float* BlendColors(Renderer& renderer,const HardwareFrameBridge::Unit& unit)
    {
        for(const auto& blend:blends)
            if(blend.table==unit.blend.get() && !memcmp(blend.palette.data(),unit.palette,1024))return blend.rgba.data();
        const auto& fitted=FittedSpritePalette(renderer,unit);
        blends.emplace_back();auto& blend=blends.back();
        blend.table=unit.blend.get();
        std::memcpy(blend.palette.data(),unit.palette,1024);
        blend.rgba=fitted.rgba;
        return blend.rgba.data();
    }

    bool Model(const HardwareFrameBridge::Unit& root,const HardwareFrameBridge::Unit& part,UnitPose::Vec3 origin,
        unsigned scale,unsigned scaleY,unsigned depth,int64_t now,int64_t frequency,std::array<float,4>& bounds)
    {
        if(depth>=16 || models.size()>=65536 || !part.skinned || !part.stockRGBA.empty() ||
            (part.skinned->lit && part.Shade().size()!=8192) ||
            (part.skinned->waterMode==2 && part.skinned->water.size()!=256))
            return Fail("model features");
        const auto& instance=*part.skinned;
        TDrawVulkan::ModelTileView view{};
        const bool canReusePose=depth==0 && lastPose.valid && instance.current.identity!=0 &&
            lastPose.mesh==instance.mesh.get() && lastPose.identity==instance.current.identity &&
            lastPose.tick==instance.current.tick && lastPose.body==instance.current.body &&
            lastPose.previous==instance.previous.get() && lastPose.smooth==instance.smooth &&
            lastPose.index<poseUsed;
        const auto childDelta=(depth>0)?GpuModels::ChildMotionDelta(root.skinned.get(),instance,origin,now,frequency,true):UnitPose::Vec3{};
        const float modelHotX=static_cast<float>(root.hotX)+childDelta.x;
        const float modelHotY=static_cast<float>(root.hotY)+childDelta.y;
        Part* storage=nullptr;
        if(canReusePose)
        {
            storage=&poses[lastPose.index];
            if(!GpuModels::PrepareNativeTile(instance,root.width,root.height,modelHotX,modelHotY,part.key,part.heightBias,
                    scale,scaleY,origin,now,frequency,view.params,storage->pose,storage->flags,bounds,&storage->pose))
                return Fail("model pose");
        }
        else
        {
            const size_t myIndex=poseUsed;
            if(poseUsed>=poses.size())poses.emplace_back();
            storage=&poses[poseUsed++];
            if(!GpuModels::PrepareNativeTile(instance,root.width,root.height,modelHotX,modelHotY,part.key,part.heightBias,
                    scale,scaleY,origin,now,frequency,view.params,storage->pose,storage->flags,bounds))
                return Fail("model pose");
            if(depth==0 && instance.current.identity!=0)
            {
                lastPose={true,instance.mesh.get(),instance.current.identity,instance.current.tick,
                    instance.current.body,instance.previous.get(),instance.smooth,myIndex};
            }
        }
        view.vertices=instance.mesh->vertices.data();view.vertexCount=unsigned(instance.mesh->vertices.size());
        view.animVertices=instance.animVertices.empty()?nullptr:instance.animVertices.data();
        view.animVertexCount=unsigned(instance.animVertices.size());
        view.bones=storage->pose.matrices.data();view.boneCount=unsigned(storage->pose.matrices.size());
        view.shadeFlags=storage->flags.data();
        view.palette=reinterpret_cast<const uint32_t*>(part.palette);
        view.shadeTable=part.Shade().data();view.waterTable=instance.water.data();view.atlas=instance.mesh->atlas.data();
        view.constructing=instance.constructing;
        view.attached=depth>0;
        view.depthBias=instance.depthBias;
        view.meshSerial=instance.mesh->cacheSerial;
        models.push_back({view,{}});
        for(const auto& child:part.attached)
        {
            const UnitPose::Vec3 next={origin.x+child.offset.x,origin.y+child.offset.y,origin.z+child.offset.z};
            if(!child.unit || !Model(root,*child.unit,next,scale,scaleY,depth+1,now,frequency,bounds))return false;
        }
        return true;
    }

    bool PackRange(size_t tileBegin,size_t tileEnd,unsigned maxWidth,unsigned maxHeight,uint64_t cap,VkExtent2D& outAtlas)
    {
        outAtlas={};
        const size_t count=tileEnd-tileBegin;
        if(!count)return true;
        packOrder.resize(count);
        for(size_t i=0;i<count;++i)packOrder[i]=tileBegin+i;
        std::stable_sort(packOrder.begin(),packOrder.end(),[&](size_t a,size_t b){
            return layers[tiles[a].layer].tile.extent.height>layers[tiles[b].layer].tile.extent.height;
        });
        packLocations.resize(count);
        packBest.clear();
        uint64_t bestArea=cap;
        for(unsigned width=256;width<=maxWidth;width*=2)
        {
            unsigned x=0,y=0,row=0;bool fits=true;
            for(size_t n=0;n<count;++n)
            {
                const auto size=layers[tiles[packOrder[n]].layer].tile.extent;
                if(size.width>=width){fits=false;break;}
                if(x+size.width+1>width){y+=row;x=row=0;}
                packLocations[n]={int32_t(x),int32_t(y)};
                x+=size.width+1;row=(std::max)(row,size.height+1);
                if(y+row>maxHeight){fits=false;break;}
            }
            const uint64_t area=uint64_t(width)*(y+row);
            if(fits && area<=bestArea)
            {
                bestArea=area;outAtlas={width,y+row};packBest=packLocations;
            }
        }
        return outAtlas.width!=0;
    }

    void CommitPackedRange()
    {
        for(size_t n=0;n<packOrder.size();++n)
        {
            const auto& tile=tiles[packOrder[n]];auto& layer=layers[tile.layer];
            layer.tile.offset=packBest[n];
            const VkRect2D viewport{{layer.tile.offset.x-layer.sourceTile.offset.x,layer.tile.offset.y-layer.sourceTile.offset.y},tile.size};
            for(size_t part=tile.first;part<tile.last;++part)
            {models[part].region=layer.tile;models[part].viewport=viewport;}
        }
    }

    bool Pack(const VkPhysicalDeviceLimits& limits)
    {
        chunks.clear();
        atlas={};
        if(tiles.empty())return true;
        const unsigned maxWidth=(std::min)({8192u,limits.maxImageDimension2D,limits.maxFramebufferWidth});
        const unsigned maxHeight=(std::min)({8192u,limits.maxImageDimension2D,limits.maxFramebufferHeight});
        const uint64_t cap=uint64_t(32)*1024*1024;
        VkExtent2D fullAtlas{};
        if(PackRange(0,tiles.size(),maxWidth,maxHeight,cap,fullAtlas))
        {
            CommitPackedRange();
            atlas=fullAtlas;
            chunks.push_back({0,uint32_t(layers.size()),0,uint32_t(models.size()),fullAtlas});
            return true;
        }
        // Dense battle exceeds one 32M-pixel atlas sheet: split into painter-order
        // chunks that reuse the same VRAM atlas without degrading AA or falling back.
        size_t tileBegin=0;
        while(tileBegin<tiles.size())
        {
            VkExtent2D bestAtlas{};
            size_t lo=tileBegin+1;
            size_t hi=tiles.size();
            if(!PackRange(tileBegin,lo,maxWidth,maxHeight,cap,bestAtlas))
                return Fail("model atlas budget");
            size_t bestEnd=lo;
            bool packReady=true;
            while(lo<hi)
            {
                const size_t mid=lo+(hi-lo+1)/2;
                VkExtent2D tryAtlas{};
                if(PackRange(tileBegin,mid,maxWidth,maxHeight,cap,tryAtlas))
                {
                    bestEnd=mid;bestAtlas=tryAtlas;lo=mid;packReady=true;
                }
                else
                {
                    hi=mid-1;packReady=false;
                }
            }
            if(!packReady && !PackRange(tileBegin,bestEnd,maxWidth,maxHeight,cap,bestAtlas))
                return Fail("model atlas budget");
            CommitPackedRange();
            const uint32_t layerFirst=tileBegin==0?0u:uint32_t(tiles[tileBegin-1].layer+1);
            const uint32_t layerEnd=bestEnd==tiles.size()?uint32_t(layers.size()):uint32_t(tiles[bestEnd-1].layer+1);
            const uint32_t modelFirst=uint32_t(tiles[tileBegin].first);
            const uint32_t modelEnd=uint32_t(tiles[bestEnd-1].last);
            chunks.push_back({layerFirst,layerEnd-layerFirst,modelFirst,modelEnd-modelFirst,bestAtlas});
            atlas.width=(std::max)(atlas.width,bestAtlas.width);
            atlas.height=(std::max)(atlas.height,bestAtlas.height);
            tileBegin=bestEnd;
        }
        return !chunks.empty() && atlas.width!=0 && atlas.height!=0;
    }

    bool Build(Renderer& renderer,const WorldFrame& frame,VkExtent2D output,const VkPhysicalDeviceLimits& limits)
    {
        Reset();
        if(!frame.unit || !frame.width || !frame.height || !frame.backgroundPrepared || frame.layers.empty() ||
            frame.indices.size()!=size_t(frame.width)*frame.height)return Fail("frame prerequisites");
        renderer.localTravel=true;renderer.motionCopyX=renderer.motionCopyY=0;
        for(const auto& layer:frame.layers)
        {
            if(!layer.counted || !layer.unit || !layer.unit->skinned || layer.unit->skinned->shadow)continue;
            const auto& motion=layer.unit->skinned->motion;
            if(!motion || !motion->displayGrid)continue;
            renderer.motionCopyX=layer.rect.left+layer.unit->hotX-motion->anchorX;
            renderer.motionCopyY=layer.rect.top+layer.unit->hotY-motion->anchorY;
            break;
        }
        LARGE_INTEGER now,frequency;QueryPerformanceCounter(&now);QueryPerformanceFrequency(&frequency);
        layers.reserve(frame.layers.size());
        for(const auto& layer:frame.layers)
        {
            if(!layer.draw)continue;
            if(!layer.unit || layer.nano>=0)return Fail("uncaptured overlay type");
            const auto& unit=*layer.unit;
            Overlay draw;draw.x=float(layer.rect.left);draw.y=float(layer.rect.top);
            draw.width=unit.width;draw.height=unit.height;draw.opacity=unit.opacity;
            if(!draw.width || !draw.height || draw.width>8192 || draw.height>8192 || !Mask(layer,draw,layers.size()))return false;
            const auto motion=layer.lineColor>=0?(layer.lineInterp?UnitPose::Vec3{}:ComposedLineMotion(renderer,layer,frame.width,frame.height,output.width,output.height)):
                (layer.effect && unit.skinned && unit.skinned->motion?VisualMotion::OnDisplayGrid(*unit.skinned->motion,VisualMotion::Offset(*unit.skinned->motion,now.QuadPart,frequency.QuadPart,unit.skinned->shadow),float(output.width)/frame.width,float(output.height)/frame.height,unit.skinned->shadow,renderer.motionCopyX,renderer.motionCopyY):
                (unit.skinned?ComposedMotion(renderer,*unit.skinned,frame.width,frame.height,output.width,output.height):UnitPose::Vec3{}));
            if(layer.gpuPolyColor>=0)
            {
                if(layer.gpuPolyColor>255)return Fail("polygon colour");
                draw.kind=Kind::Polygon;
                draw.colorIndex=static_cast<uint32_t>(layer.gpuPolyColor);
                for(int k=0;k<6;++k)draw.quadVerts[k]=layer.gpuQuadXY[k];
            }
            else if(layer.gpuTexturedQuad)
            {
                if(!layer.sprite || !PrepareSpritePixels(*layer.sprite))return Fail("quad sprite");
                const auto& sprite=*layer.sprite;
                draw.kind=Kind::TexturedQuad;
                draw.sprite=sprite.pixels.data();
                draw.spriteSerial=sprite.cacheSerial;
                draw.spriteWidth=sprite.width;
                draw.spriteHeight=sprite.height;
                AccountSprite(draw.sprite,size_t(sprite.width)*sprite.height);
                for(int k=0;k<8;++k){draw.quadVerts[k]=layer.gpuQuadXY[k];draw.quadUV[k]=layer.gpuQuadUV[k];}
            }
            else if(layer.gpuGrayRect)
            {
                draw.kind=Kind::GrayRect;
                draw.fogDither=layer.fogDither;
            }
            else if(layer.gpuGraySprite)
            {
                if(!layer.sprite || !PrepareSpritePixels(*layer.sprite))return Fail("gray sprite");
                const auto& sprite=*layer.sprite;
                if(sprite.width!=draw.width || sprite.height!=draw.height)return Fail("gray sprite extent");
                draw.kind=Kind::GraySprite;
                draw.key=sprite.key;
                draw.fogDither=layer.fogDither;
                draw.sprite=sprite.pixels.data();
                draw.spriteSerial=sprite.cacheSerial;
                AccountSprite(draw.sprite,size_t(draw.width)*draw.height);
            }
            else if(layer.sprite)
            {
                const auto& sprite=*layer.sprite;
                if(sprite.width!=draw.width || sprite.height!=draw.height || layer.spriteMode<0 || layer.spriteMode>2 ||
                    !PrepareSpritePixels(sprite))return Fail("sprite resource");
                draw.kind=static_cast<Kind>(1+layer.spriteMode);draw.key=sprite.key;draw.sprite=sprite.pixels.data();
                draw.spriteSerial=sprite.cacheSerial;
                AccountSprite(draw.sprite,size_t(draw.width)*draw.height);
                if(layer.spriteMode==1){draw.opacity*=2;draw.blendPalette=BlendColors(renderer,unit);}
                if(layer.spriteMotion && draw.maskMode==0)
                {
                    const auto sm=VisualMotion::Offset(*layer.spriteMotion,now.QuadPart,frequency.QuadPart,layer.spriteShadow);
                    draw.x+=sm.x;draw.y+=sm.y;
                }
            }
            else if(layer.lineColor>=0)
            {
                if(layer.lineColor>255)return Fail("selection colour");
                draw.kind=Kind::Line;draw.rgba=LineColorRgba(layer);
                draw.antialias=unit.rasterScale>1 || unit.rasterScaleY>1;
                UnitPose::Vec3 m0=motion,m1=motion;
                if(layer.lineInterp)
                {
                    if(layer.lineBoltLerp)
                    {
                        const auto mh=layer.lineMotion?VisualMotion::Offset(*layer.lineMotion,now.QuadPart,frequency.QuadPart,false):UnitPose::Vec3{};
                        const auto mt=layer.lineTailMotion?VisualMotion::Offset(*layer.lineTailMotion,now.QuadPart,frequency.QuadPart,false):UnitPose::Vec3{};
                        m0={mt.x+(mh.x-mt.x)*layer.lineU0,mt.y+(mh.y-mt.y)*layer.lineU0,0.f};
                        m1={mt.x+(mh.x-mt.x)*layer.lineU1,mt.y+(mh.y-mt.y)*layer.lineU1,0.f};
                    }
                    else
                    {
                        m0=layer.lineMotion?VisualMotion::Offset(*layer.lineMotion,now.QuadPart,frequency.QuadPart,false):UnitPose::Vec3{};
                        m1=layer.lineTailMotion?VisualMotion::Offset(*layer.lineTailMotion,now.QuadPart,frequency.QuadPart,false):UnitPose::Vec3{};
                    }
                }
                draw.x0=layer.lineX0+.5f+layer.lineFractions[0]+m0.x;
                draw.y0=layer.lineY0+.5f+layer.lineFractions[1]+m0.y;
                draw.x1=layer.lineX1+.5f+layer.lineFractions[2]+m1.x;
                draw.y1=layer.lineY1+.5f+layer.lineFractions[3]+m1.y;
            }
            else
            {
                draw.kind=Kind::Model;
                const bool fastEffect=layer.effect && draw.maskMode==0;
                draw.clipTravel=!fastEffect;
                if(layer.effect && draw.maskMode!=0)
                {
                    draw.travelX=0;draw.travelY=0;
                }
                else
                {
                    draw.x+=motion.x;draw.y+=motion.y;draw.travelX=motion.x;draw.travelY=motion.y;
                }
                unsigned sx=unit.rasterScale,sy=unit.rasterScaleY?unit.rasterScaleY:sx;
                if(!sx || !sy || sx>4 || sy>4)return Fail("model sample grid");
                const unsigned fullWidth=unit.width*sx,fullHeight=unit.height*sy;
                std::array<float,4> bounds{{float(fullWidth),float(fullHeight),0,0}};
                const size_t first=models.size();
                if(!Model(unit,unit,{},sx,sy,0,now.QuadPart,frequency.QuadPart,bounds))return false;
                auto clamp=[](float value,unsigned limit){return unsigned((std::max)(0.f,(std::min)(value,float(limit))));};
                const unsigned left=clamp(std::floor(bounds[0])-4,fullWidth-1);
                const unsigned top=clamp(std::floor(bounds[1])-4,fullHeight-1);
                const unsigned right=(std::max)(left+1,clamp(std::ceil(bounds[2])+4,fullWidth));
                const unsigned bottom=(std::max)(top+1,clamp(std::ceil(bounds[3])+4,fullHeight));
                draw.sourceTile={{int32_t(left),int32_t(top)},{fullWidth,fullHeight}};
                draw.tile.extent={right-left,bottom-top};
                tiles.push_back({layers.size(),first,models.size(),{fullWidth,fullHeight}});
            }
            layers.push_back(draw);
        }
        // Verify exact worst-case OverlayPass::Upload size (commands + palette +
        // masks + distinct sprites assuming zero cache hits + blend palettes)
        // against OverlayPass's 32 MB upload buffer cap so an over-budget frame
        // falls back to stock cleanly instead of closing Vulkan.
        {
            const uint64_t align=(std::max)(uint64_t(4),uint64_t(limits.minStorageBufferOffsetAlignment));
            const uint64_t cmdBytes=uint64_t(layers.size())*96ull;
            const uint64_t dataStart=(cmdBytes+align-1)&~(align-1);
            const uint64_t dataBytes=1024ull+uint64_t(maskBytes)+uint64_t(spriteBytes)+uint64_t(blends.size())*4096ull;
            constexpr uint64_t kOverlayUploadLimit=32ull*1024ull*1024ull;
            if(cmdBytes>limits.maxStorageBufferRange ||
               dataBytes>limits.maxStorageBufferRange ||
               dataStart+dataBytes>kOverlayUploadLimit)
                return Fail("overlay upload budget");
        }
        // Resolve packed mask pointers after packedMasks finishes growing.
        for(size_t i=0;i<packedMaskLayerIdx.size();++i)
            layers[packedMaskLayerIdx[i]].mask=packedMasks.data()+packedMaskByteOffset[i];
        return !layers.empty() && Pack(limits);
    }
};
