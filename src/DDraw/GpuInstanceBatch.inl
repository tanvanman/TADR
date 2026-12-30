// Optional instancing and bounded streaming batches for independent model tiles.
// World painter order is unchanged: only independent offscreen work is grouped.
namespace
{
    GLuint instanceProgram=0,effectProgram=0;bool instanceAttempted=false,effectAttempted=false;unsigned instanceCalls=0,instanceModels=0,effectCalls=0,effectModels=0;
    struct EffectGeometry {GLuint vao=0,buffer=0;unsigned seen=0;size_t bytes=0;std::vector<std::weak_ptr<const Mesh>> meshes;};
    std::vector<EffectGeometry> effectGeometry;size_t effectGeometryBytes=0;unsigned effectGeometryClock=0;
    struct EffectVertex {Vertex vertex;float drawIndex;};
    std::vector<EffectVertex> effectStream;
    struct EffectMaterial {unsigned width=0,height=0,seen=0;std::vector<BYTE> pixels;GLuint texture=0;};
    std::vector<EffectMaterial> effectMaterials;size_t effectMaterialBytes=0;unsigned effectMaterialClock=0;
    std::map<const char*,GLint> instanceUniforms,effectUniforms;
    bool InstanceProgram(bool merged=false)
    {
        auto& activeProgram=merged?effectProgram:instanceProgram;
        auto& attempted=merged?effectAttempted:instanceAttempted;
        if(attempted)return activeProgram!=0;attempted=true;if(!merged && !a.DrawArraysInstanced)return false;
        const char* vertex=R"GLSL(#version 140
in vec3 position;in vec3 normal;in vec4 material;in vec4 quad;in vec4 rect;in float textured;in vec3 bary;in vec3 boundary;
uniform vec4 bones[384],pieceShade[32],images[32],tiles[32];uniform vec2 pageSize;uniform float rasterSnap;
uniform int boneCount,lit,shadowPass;uniform vec3 sun;uniform float shadeScale,zeroShade;
out vec2 uv,qh;flat out vec2 qab;flat out vec4 bounds;flat out float flatIndex,isTexture;
out float row,heightKey,localHeight;out vec3 edgeBary;flat out vec3 edgeBoundary;
void main(){
 int i=gl_InstanceID,p=i*boneCount+int(material.z+.5),b=p*3;vec4 v=vec4(position,1);
 vec3 m=vec3(dot(bones[b],v),dot(bones[b+1],v),dot(bones[b+2],v));
 m=floor(m*65536.0+.5)/65536.0;
 vec3 normalWorld=vec3(dot(bones[b].xyz,normal),dot(bones[b+1].xyz,normal),dot(bones[b+2].xyz,normal));
 int shade=int(dot(normalWorld,sun)*shadeScale)&31;float flags=pieceShade[p/4][p%4];
 row=lit==0?-1.0:mod(flags,2.0)>.5?float(shade==0?int(zeroShade):shade):-1.0;
 if(shadowPass==1 && flags<2.0)m=vec3(0);
 vec2 pixel=(shadowPass==1?vec2(m.x+m.y*.25,-m.z-m.y*.25):vec2(m.x,-m.z-m.y*.5))+images[i].zw;
 pixel=floor(pixel*tiles[i].zw*rasterSnap+.5)/(tiles[i].zw*rasterSnap);
 gl_ClipDistance[0]=pixel.x;gl_ClipDistance[1]=images[i].x-pixel.x;
 gl_ClipDistance[2]=pixel.y;gl_ClipDistance[3]=images[i].y-pixel.y;
 gl_Position=vec4((tiles[i].xy+pixel*tiles[i].zw)/pageSize*2.0-1.0,0,1);
 uv=material.xy;qh=quad.xy;qab=quad.zw;bounds=rect;flatIndex=material.w;isTexture=textured;
 heightKey=m.y;localHeight=m.y;edgeBary=bary;edgeBoundary=boundary;
})GLSL";
        std::string mergedVertex;
        if(merged)
        {
            mergedVertex=vertex;mergedVertex.replace(mergedVertex.find("140"),3,"130");auto at=mergedVertex.find("void main(){");mergedVertex.insert(at,"in float drawIndex;\n");
            at=mergedVertex.find("gl_InstanceID");mergedVertex.replace(at,13,"int(drawIndex+.5)");
        }
        GLuint stages[2]={};const char* sources[]={merged?mergedVertex.c_str():vertex,fs};
        for(unsigned i=0;i<2;++i)
        {
            stages[i]=a.CreateShader(i?0x8B30:0x8B31);a.ShaderSource(stages[i],1,&sources[i],nullptr);a.CompileShader(stages[i]);
            GLint ok=0;a.GetShaderiv(stages[i],0x8B81,&ok);if(!ok){char message[2048]={};a.GetShaderInfoLog(stages[i],sizeof(message),nullptr,message);OutputDebugStringA(message);for(GLuint stage:stages)if(stage)a.DeleteShader(stage);return false;}
        }
        activeProgram=a.CreateProgram();for(GLuint stage:stages)a.AttachShader(activeProgram,stage);
        const char* names[]={"position","normal","material","quad","rect","textured","bary","boundary"};for(unsigned i=0;i<8;++i)a.BindAttribLocation(activeProgram,i,names[i]);
        if(merged)a.BindAttribLocation(activeProgram,8,"drawIndex");
        a.LinkProgram(activeProgram);GLint linked=0;a.GetProgramiv(activeProgram,0x8B82,&linked);for(GLuint stage:stages)a.DeleteShader(stage);if(!linked){a.DeleteProgram(activeProgram);activeProgram=0;return false;}return true;
    }
}
void ResetBatchContext(bool owned)
{
    if(owned)
    {
        for(auto& g:effectGeometry){a.DeleteVertexArrays(1,&g.vao);a.DeleteBuffers(1,&g.buffer);}
        for(auto& m:effectMaterials)glDeleteTextures(1,&m.texture);
        if(instanceProgram)a.DeleteProgram(instanceProgram);if(effectProgram)a.DeleteProgram(effectProgram);
    }
    instanceProgram=effectProgram=0;instanceAttempted=effectAttempted=false;instanceUniforms.clear();effectUniforms.clear();
    effectGeometry.clear();effectGeometryBytes=0;effectGeometryClock=0;effectMaterials.clear();effectMaterialBytes=0;effectMaterialClock=0;
    std::vector<EffectVertex>().swap(effectStream);
}
#ifdef TADR_MODEL_TEST
namespace {bool instancingAllowed=true;}
void AllowInstancing(bool enabled){instancingAllowed=enabled;}
#endif
static bool DrawModelBatch(const std::vector<InstanceDraw>& draws,unsigned pageWidth,unsigned pageHeight,bool merged)
{
#ifdef TADR_MODEL_TEST
    if(!instancingAllowed || (merged && !effectBatchingAllowed))return false;
#endif
    if(!batch || draws.size()<2 || draws.size()>32 || !pageWidth || !pageHeight || !InstanceProgram(merged))return false;
    const auto& first=draws.front();if(!first.instance || !first.palette)return false;
    const auto& mesh=first.instance->mesh;if(!mesh || !Valid(*first.instance))return false;
    unsigned boneCount=static_cast<unsigned>(mesh->skeleton.joints.size());if(!boneCount || boneCount*draws.size()>128 || (merged && boneCount!=1))return false;
    size_t vertexCount=0;
    std::array<float,128*12> matrices={};std::array<float,128> flags={};std::array<float,32*4> images={},tiles={};
    LARGE_INTEGER now,frequency;QueryPerformanceCounter(&now);QueryPerformanceFrequency(&frequency);
    for(size_t i=0;i<draws.size();++i)
    {
        const auto& d=draws[i];if(!d.instance || !d.palette)return false;const auto& m=*d.instance;
        if(!m.mesh || !m.animVertices.empty() || (!merged && m.mesh!=mesh) || (merged && (m.mesh->skeleton.joints.size()!=1 || m.mesh->atlasWidth!=mesh->atlasWidth || m.mesh->atlasHeight!=mesh->atlasHeight || m.mesh->atlas!=mesh->atlas)) || !Valid(m) || m.current.pieces.size()!=boneCount || m.constructing || m.lit!=first.instance->lit || m.shadow!=first.instance->shadow || m.waterMode!=first.instance->waterMode || m.waterCut!=first.instance->waterCut || m.digCut!=first.instance->digCut ||
            m.shadeScale!=first.instance->shadeScale || m.zeroShade!=first.instance->zeroShade || memcmp(&m.sun,&first.instance->sun,sizeof(m.sun)) || (m.lit && (!d.shade || !first.shade || d.shade->size()!=8192 || (d.shade!=first.shade && *d.shade!=*first.shade))) || (m.waterMode==2 && (m.water.size()!=256 || m.water!=first.instance->water)) ||
            (merged && ((d.scale!=1 && d.scale!=2 && d.scale!=4) || (d.scaleY!=d.scale && d.scaleY*2!=d.scale))) || d.key!=first.key || d.heightBias!=first.heightBias || memcmp(d.palette,first.palette,1024) || !d.width || !d.height || !d.scale || !d.scaleY ||
            d.x+static_cast<size_t>(d.width)*d.scale>pageWidth || d.y+static_cast<size_t>(d.height)*d.scaleY>pageHeight)return false;
        vertexCount+=m.mesh->vertices.size();if(merged && vertexCount>32768)return false;
        UnitPose::Result temporary;const auto* pose=Posed(m,temporary);if(!pose || pose->matrices.size()!=boneCount)return false;
        for(unsigned joint=0;joint<boneCount;++joint){std::copy_n(pose->matrices[joint].data(),12,matrices.data()+(i*boneCount+joint)*12);flags[i*boneCount+joint]=(PieceShaded(pose->flags[joint])?1.f:0.f)+((pose->flags[joint]&2)?2.f:0.f);}
        auto motion=localTiles?UnitPose::Vec3{}:ViewOffset(m);float image[]={static_cast<float>(d.width),static_cast<float>(d.height),d.hotX+motion.x,d.hotY+motion.y};
        float tile[]={static_cast<float>(d.x),static_cast<float>(d.y),static_cast<float>(d.scale),static_cast<float>(d.scaleY)};
        std::copy_n(image,4,images.data()+i*4);std::copy_n(tile,4,tiles.data()+i*4);
    }
    GLuint texture=0;
    if(merged)
    {
        // Engine effect nodes can contain already distinct local geometry. Keep
        // every vertex/material intact and attach only its independent tile ID.
        auto geometry=std::find_if(effectGeometry.begin(),effectGeometry.end(),[&](const EffectGeometry& g)
        {
            if(g.meshes.size()!=draws.size())return false;
            for(size_t n=0;n<draws.size();++n)if(g.meshes[n].lock()!=draws[n].instance->mesh)return false;
            return true;
        });
        if(geometry==effectGeometry.end())
        {
            size_t bytes=vertexCount*sizeof(EffectVertex);EffectGeometry entry;
            if(effectGeometry.size()>=64 || effectGeometryBytes+bytes>16*1024*1024)
            {
                auto old=std::min_element(effectGeometry.begin(),effectGeometry.end(),[](const EffectGeometry& a,const EffectGeometry& b){return a.seen<b.seen;});
                entry.vao=old->vao;entry.buffer=old->buffer;effectGeometryBytes-=old->bytes;effectGeometry.erase(old);
            }
            while(!effectGeometry.empty() && effectGeometryBytes+bytes>16*1024*1024)
            {
                auto old=std::min_element(effectGeometry.begin(),effectGeometry.end(),[](const EffectGeometry& a,const EffectGeometry& b){return a.seen<b.seen;});effectGeometryBytes-=old->bytes;a.DeleteVertexArrays(1,&old->vao);a.DeleteBuffers(1,&old->buffer);effectGeometry.erase(old);
            }
            effectStream.clear();effectStream.reserve(vertexCount);
            for(size_t i=0;i<draws.size();++i){entry.meshes.push_back(draws[i].instance->mesh);for(const auto& v:draws[i].instance->mesh->vertices)effectStream.push_back({v,static_cast<float>(i)});}
            if(!entry.vao){a.GenVertexArrays(1,&entry.vao);a.GenBuffers(1,&entry.buffer);}
            a.BindVertexArray(entry.vao);a.BindBuffer(0x8892,entry.buffer);
            a.BufferData(0x8892,effectStream.size()*sizeof(EffectVertex),effectStream.data(),0x88E0);
            using V=Vertex;const unsigned offsets[]={offsetof(V,position),offsetof(V,normal),offsetof(V,u),offsetof(V,qx),offsetof(V,rx),offsetof(V,textured),offsetof(V,bary),offsetof(V,boundary),offsetof(EffectVertex,drawIndex)};
            const int sizes[]={3,3,4,4,4,1,3,3,1};
            for(unsigned n=0;n<9;++n){a.EnableVertexAttribArray(n);a.VertexAttribPointer(n,sizes[n],GL_FLOAT,GL_FALSE,sizeof(EffectVertex),reinterpret_cast<const void*>(offsets[n]));}
            entry.bytes=bytes;effectGeometryBytes+=bytes;effectGeometry.push_back(std::move(entry));geometry=effectGeometry.end()-1;
        }
        geometry->seen=++effectGeometryClock;a.BindVertexArray(geometry->vao);
        auto material=std::find_if(effectMaterials.begin(),effectMaterials.end(),[&](const EffectMaterial& m){return m.width==mesh->atlasWidth && m.height==mesh->atlasHeight && m.pixels==mesh->atlas;});
        if(material==effectMaterials.end())
        {
            if(mesh->atlas.size()>8*1024*1024)return false;
            while(!effectMaterials.empty() && (effectMaterials.size()>=64 || effectMaterialBytes+mesh->atlas.size()>8*1024*1024))
            {
                auto old=std::min_element(effectMaterials.begin(),effectMaterials.end(),[](const EffectMaterial& a,const EffectMaterial& b){return a.seen<b.seen;});effectMaterialBytes-=old->pixels.size();glDeleteTextures(1,&old->texture);effectMaterials.erase(old);
            }
            EffectMaterial m;m.width=mesh->atlasWidth;m.height=mesh->atlasHeight;m.pixels=mesh->atlas;glGenTextures(1,&m.texture);a.ActiveTexture(0x84C0);glBindTexture(GL_TEXTURE_2D,m.texture);Parameters();
            glTexImage2D(GL_TEXTURE_2D,0,GL_LUMINANCE8,m.width,m.height,0,GL_LUMINANCE,GL_UNSIGNED_BYTE,m.pixels.data());effectMaterialBytes+=m.pixels.size();effectMaterials.push_back(std::move(m));material=effectMaterials.end()-1;
        }
        material->seen=++effectMaterialClock;texture=material->texture;
    }
    else {auto* geometry=Geometry(mesh);a.BindVertexArray(geometry->vao);texture=geometry->atlas;}
    GLuint selectedProgram=merged?effectProgram:instanceProgram;a.UseProgram(selectedProgram);
    auto& uniforms=merged?effectUniforms:instanceUniforms;
    auto loc=[&](const char* name){auto found=uniforms.find(name);if(found!=uniforms.end())return found->second;GLint value=a.GetUniformLocation(selectedProgram,name);uniforms[name]=value;return value;};
    a.Uniform1f(loc("crispTextures"),ModelOptions::Crisp()?1.f:0.f);
    a.Uniform4fv(loc("bones[0]"),static_cast<GLsizei>(draws.size()*boneCount*3),matrices.data());a.Uniform4fv(loc("pieceShade[0]"),static_cast<GLsizei>((draws.size()*boneCount+3)/4),flags.data());a.Uniform1i(loc("boneCount"),boneCount);a.Uniform4fv(loc("images[0]"),static_cast<GLsizei>(draws.size()),images.data());a.Uniform4fv(loc("tiles[0]"),static_cast<GLsizei>(draws.size()),tiles.data());
    a.Uniform2f(loc("pageSize"),static_cast<float>(pageWidth),static_cast<float>(pageHeight));a.Uniform1f(loc("rasterSnap"),rasterSnapGrid);
    a.Uniform1f(loc("outputKey"),first.key);a.Uniform1f(loc("heightBias"),first.heightBias);a.Uniform2f(loc("atlasSize"),static_cast<float>(mesh->atlasWidth),static_cast<float>(mesh->atlasHeight));
    a.Uniform1i(loc("shadowPass"),static_cast<int>(first.instance->shadow));a.Uniform1i(loc("lit"),first.instance->lit?1:0);a.Uniform3f(loc("sun"),first.instance->sun.x,first.instance->sun.y,first.instance->sun.z);a.Uniform1f(loc("shadeScale"),first.instance->shadeScale);a.Uniform1f(loc("zeroShade"),first.instance->zeroShade);
    a.Uniform1i(loc("waterMode"),first.instance->waterMode);a.Uniform1f(loc("waterCut"),first.instance->waterCut);a.Uniform1f(loc("digCut"),first.instance->digCut);a.Uniform1i(loc("buildPass"),0);
    a.ActiveTexture(0x84C0);glBindTexture(GL_TEXTURE_2D,texture);a.Uniform1i(loc("atlas"),0);
    a.ActiveTexture(0x84C1);glBindTexture(GL_TEXTURE_2D,paletteTexture);
    if(!havePalette || memcmp(uploadedPalette.data(),first.palette,1024)){if(!havePalette)Parameters();glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,256,1,0,GL_RGBA,GL_UNSIGNED_BYTE,first.palette);memcpy(uploadedPalette.data(),first.palette,1024);havePalette=true;}a.Uniform1i(loc("palette"),1);
    a.ActiveTexture(0x84C2);glBindTexture(GL_TEXTURE_2D,shadeTexture);if(first.instance->lit && first.shade && uploadedShade!=*first.shade){if(uploadedShade.empty())Parameters();glTexImage2D(GL_TEXTURE_2D,0,GL_LUMINANCE8,256,32,0,GL_LUMINANCE,GL_UNSIGNED_BYTE,first.shade->data());uploadedShade=*first.shade;}a.Uniform1i(loc("shd"),2);a.ActiveTexture(0x84C3);glBindTexture(GL_TEXTURE_2D,waterTexture);if(first.instance->waterMode==2 && uploadedWater!=first.instance->water){if(uploadedWater.empty())Parameters();glTexImage2D(GL_TEXTURE_2D,0,GL_LUMINANCE8,256,1,0,GL_LUMINANCE,GL_UNSIGNED_BYTE,first.instance->water.data());uploadedWater=first.instance->water;}a.Uniform1i(loc("water"),3);
    GLboolean clips[4];for(unsigned i=0;i<4;++i){clips[i]=glIsEnabled(0x3000+i);glEnable(0x3000+i);}
    glEnable(GL_CULL_FACE);glFrontFace(GL_CCW);glCullFace(GL_BACK);
    if(merged)glDrawArrays(GL_TRIANGLES,0,static_cast<GLsizei>(vertexCount));
    else a.DrawArraysInstanced(GL_TRIANGLES,0,static_cast<GLsizei>(mesh->vertices.size()),static_cast<GLsizei>(draws.size()));
    for(unsigned i=0;i<4;++i)if(!clips[i])glDisable(0x3000+i);
    if(merged){++effectCalls;effectModels+=static_cast<unsigned>(draws.size());}
    else {++instanceCalls;instanceModels+=static_cast<unsigned>(draws.size());}return glGetError()==GL_NO_ERROR;
}
bool DrawInstances(const std::vector<InstanceDraw>& draws,unsigned width,unsigned height){return DrawModelBatch(draws,width,height,false);}
bool DrawEffects(const std::vector<InstanceDraw>& draws,unsigned width,unsigned height){return DrawModelBatch(draws,width,height,true);}
void EffectStatistics(unsigned& calls,unsigned& models){calls=effectCalls;models=effectModels;}
void InstanceStatistics(unsigned& draws,unsigned& instances){draws=instanceCalls;instances=instanceModels;}
