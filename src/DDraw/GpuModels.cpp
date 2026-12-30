#include "config.h"
#if HARDWARE_RENDERER_ENABLE
#include "ModelOptions.h"
#define NOMINMAX
#include "GpuModels.h"
// Bilinear quad inversion adapted from Code-Herder, copyright 2026, MIT.
// Full notice: GpuModels.LICENSE.txt.
#include <GL/gl.h>
#include "ModelGlCore.h"
#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <cmath>
#include <map>
#include <cstring>
#include <string>
#include <list>
#include <type_traits>
#ifdef TADR_MODEL_TEST
#include "Vulkan/ModelTileInput.h"
#endif

#pragma comment(lib,"opengl32.lib")
#pragma comment(lib,"gdi32.lib")
#pragma comment(lib,"user32.lib")

namespace
{
    struct Api
    {
        GLuint (APIENTRY *CreateShader)(GLenum);void (APIENTRY *ShaderSource)(GLuint,GLsizei,const char* const*,const GLint*);
        void (APIENTRY *CompileShader)(GLuint);void (APIENTRY *GetShaderiv)(GLuint,GLenum,GLint*);
        void (APIENTRY *GetShaderInfoLog)(GLuint,GLsizei,GLsizei*,char*);void (APIENTRY *DeleteShader)(GLuint);
        GLuint (APIENTRY *CreateProgram)();void (APIENTRY *DeleteProgram)(GLuint);void (APIENTRY *AttachShader)(GLuint,GLuint);
        void (APIENTRY *BindAttribLocation)(GLuint,GLuint,const char*);void (APIENTRY *LinkProgram)(GLuint);
        void (APIENTRY *GetProgramiv)(GLuint,GLenum,GLint*);void (APIENTRY *UseProgram)(GLuint);
        GLint (APIENTRY *GetUniformLocation)(GLuint,const char*);void (APIENTRY *Uniform1i)(GLint,GLint);
        void (APIENTRY *Uniform1f)(GLint,GLfloat);void (APIENTRY *Uniform2f)(GLint,GLfloat,GLfloat);
        void (APIENTRY *Uniform3f)(GLint,GLfloat,GLfloat,GLfloat);void (APIENTRY *Uniform4fv)(GLint,GLsizei,const GLfloat*);
        void (APIENTRY *GenBuffers)(GLsizei,GLuint*);void (APIENTRY *DeleteBuffers)(GLsizei,const GLuint*);
        void (APIENTRY *BindBuffer)(GLenum,GLuint);void (APIENTRY *BufferData)(GLenum,ptrdiff_t,const void*,GLenum);
        void (APIENTRY *GenVertexArrays)(GLsizei,GLuint*);void (APIENTRY *DeleteVertexArrays)(GLsizei,const GLuint*);
        void (APIENTRY *BindVertexArray)(GLuint);void (APIENTRY *EnableVertexAttribArray)(GLuint);
        void (APIENTRY *VertexAttribPointer)(GLuint,GLint,GLenum,GLboolean,GLsizei,const void*);
        void (APIENTRY *ActiveTexture)(GLenum);
        void (APIENTRY *DrawArraysInstanced)(GLenum,GLint,GLsizei,GLsizei);
    } a={};
    HGLRC context=nullptr;GLuint program=0,paletteTexture=0,shadeTexture=0,waterTexture=0,animVao=0,animBuffer=0;float rasterSnapGrid=128;unsigned uploads=0,clockStamp=0;size_t geometryBytes=0;
    std::map<const char*,GLint> uniformLocations;
    struct UniformValue {BYTE bytes=0,kind=0;std::array<BYTE,16> data={};};
    std::array<UniformValue,2048> uniformValues={};
    std::array<float,256> uploadedFlags={};size_t uploadedFlagCount=0;
    bool UniformChanged(GLint location,const void* data,BYTE bytes,BYTE kind)
    {
        if(location<0)return false;if(static_cast<size_t>(location)>=uniformValues.size())return true;
        auto& old=uniformValues[location];if(old.bytes==bytes && old.kind==kind && !memcmp(old.data.data(),data,bytes))return false;
        old.bytes=bytes;old.kind=kind;memcpy(old.data.data(),data,bytes);return true;
    }
    void Set1f(GLint location,float x){if(UniformChanged(location,&x,4,1))a.Uniform1f(location,x);}
    void Set1i(GLint location,int x){if(UniformChanged(location,&x,4,2))a.Uniform1i(location,x);}
    void Set2f(GLint location,float x,float y){float v[]={x,y};if(UniformChanged(location,v,8,1))a.Uniform2f(location,x,y);}
    void Set3f(GLint location,float x,float y,float z){float v[]={x,y,z};if(UniformChanged(location,v,12,1))a.Uniform3f(location,x,y,z);}

    std::vector<BYTE> uploadedShade,uploadedWater;std::array<DWORD,256> uploadedPalette={};bool havePalette=false;
#ifdef TADR_MODEL_TEST
    bool recoveryCells=true,recoveryOptimisations=true,recoveryFloors=true,effectBatchingAllowed=true,captureOptimisations=true,recovery46=true;
#else
    constexpr bool recoveryCells=true,recoveryOptimisations=true,recoveryFloors=true,effectBatchingAllowed=true,captureOptimisations=true,recovery46=true;
#endif
    bool batch=false,batchAllowed=true,localTiles=false;
    LARGE_INTEGER batchNow={},batchFrequency={};std::map<const GpuModels::Instance*,UnitPose::Result> poseCache;size_t poseCacheBytes=0;
    const UnitPose::Result* Posed(const GpuModels::Instance& instance,UnitPose::Result& temporary)
    {
        if(batch){auto found=poseCache.find(&instance);if(found!=poseCache.end())return &found->second;}
        LARGE_INTEGER now=batchNow,frequency=batchFrequency;if(!batch){QueryPerformanceCounter(&now);QueryPerformanceFrequency(&frequency);}
        if(!UnitPose::Compose(instance.mesh->skeleton,instance.current,instance.previous.get(),now.QuadPart,frequency.QuadPart,instance.smooth,temporary))return nullptr;
        size_t bytes=temporary.matrices.size()*sizeof(UnitPose::Matrix)+temporary.flags.size()+64;
        if(batch && poseCache.size()<4096 && poseCacheBytes+bytes<=16*1024*1024){poseCacheBytes+=bytes;return &poseCache.emplace(&instance,std::move(temporary)).first->second;}return &temporary;
    }
    struct SavedBindings {GLint vao=0,buffer=0,program=0,active=0,pbo=0,textures[4]={},front=0,cull=0;GLboolean culling=GL_FALSE;} savedBatch;
    struct Cached
    {
        std::shared_ptr<const GpuModels::Mesh> mesh;
        GLuint vao=0,buffer=0,atlas=0;unsigned seen=0;
        struct Bounds {UnitPose::Vec3 minimum,maximum;bool valid=false;};std::vector<Bounds> bounds;
        size_t bytes=0;std::list<const GpuModels::Mesh*>::iterator age;
    };
    std::map<const GpuModels::Mesh*,Cached> meshes;
    std::list<const GpuModels::Mesh*> geometryAge;
#include "GpuBoundsCache.inl"
    const char* vs=R"GLSL(#version 130
in vec3 position;in vec3 normal;in vec4 material;in vec4 quad;in vec4 rect;in float textured;in vec3 bary;in vec3 boundary;
uniform vec4 bones[768];uniform vec4 pieceShade[64];
uniform vec2 imageSize,hot,wireScale;uniform float rasterSnap;uniform vec3 sun,origin;uniform float shadeScale,zeroShade,depthBias;uniform int lit,shadowPass;
out vec2 uv,qh;flat out vec2 qab;flat out vec4 bounds;flat out float flatIndex,isTexture;
out float row,heightKey,localHeight;out vec3 edgeBary;flat out vec3 edgeBoundary;
void main(){
 int p=int(material.z+.5),b=p*3;vec4 v=vec4(position,1);
 vec3 m=vec3(dot(bones[b],v),dot(bones[b+1],v),dot(bones[b+2],v));
 m=floor(m*65536.0+.5)/65536.0;
 float flags=pieceShade[p/4][p%4];row=-1.0;
 if(lit!=0 && mod(flags,2.0)>.5){vec3 n=vec3(dot(bones[b].xyz,normal),dot(bones[b+1].xyz,normal),dot(bones[b+2].xyz,normal));int r=int(dot(n,sun)*shadeScale)&31;row=float(r==0?int(zeroShade):r);}
 if((shadowPass==1 || shadowPass==2) && flags<2.0)m=vec3(0);
 localHeight=m.y;m+=origin;vec2 pixel=(shadowPass==1?vec2(m.x+m.y*.25,-m.z-m.y*.25):vec2(m.x,-m.z-m.y*.5))+hot;
 pixel=floor(pixel*wireScale*rasterSnap+.5)/(wireScale*rasterSnap);
 gl_Position=vec4(pixel/imageSize*2.0-1.0,0,1);
 uv=material.xy;qh=quad.xy;qab=quad.zw;bounds=rect;
 flatIndex=material.w;isTexture=textured;heightKey=(shadowPass==3)?(origin.y+depthBias):(m.y+depthBias);edgeBary=bary;edgeBoundary=boundary;
})GLSL";
    // Quad inversion follows Code-Herder's MIT native shader. This preserves a
    // whole quad's texture map rather than stretching it separately per triangle.
    const char* fs=R"GLSL(#version 130
uniform sampler2D atlas,palette,shd,water;uniform vec2 atlasSize;
uniform float crispTextures,outputKey,heightBias,nanoThreshold,wireIndex,waterCut,digCut;uniform vec2 wireScale;uniform vec3 nanoColors;uniform int buildPass,waterMode,shadowPass;
in vec2 uv,qh;flat in vec2 qab;flat in vec4 bounds;flat in float flatIndex,isTexture;
in float row,heightKey,localHeight;in vec3 edgeBary;flat in vec3 edgeBoundary;out vec4 color;
vec2 quadST(vec2 h,vec2 ab){vec2 g=ab-1.0;float k=1.0+h.x*g.y-h.y*g.x;
 float t=2.0*h.y/max(k+sqrt(max(k*k+4.0*g.x*h.y,0.0)),1e-6);
 return vec2(h.x/max(1.0+g.x*t,1e-6),t);}
float plane(){return mod(floor(localHeight)+heightBias,256.0);}
vec4 lookup(float index){if(row>=0.0)index=floor(texture(shd,vec2((index+.5)/256.0,(clamp(floor(row+.0001),0.0,31.0)+.5)/32.0)).r*255.0+.5);
 if(abs(index-outputKey)<.5)return vec4(0);
 if(buildPass==1){float c;
  if(nanoThreshold<0.0)c=abs(uv.x+nanoThreshold)<=2.0?nanoColors.y:nanoColors.x;
  else c=plane()<max(nanoThreshold-4.0,0.0)?nanoColors.z:plane()<nanoThreshold?nanoColors.y:nanoColors.x;
  if(c< -1.5)return vec4(0);if(c>=0.0)index=c;}
 if(buildPass==2)index=wireIndex;
 if(waterMode==2 && plane()<=waterCut)index=floor(texture(water,vec2((index+.5)/256.0,.5)).r*255.0+.5);
 return vec4(texture(palette,vec2((index+.5)/256.0,.5)).rgb,1);}
vec4 tap(vec2 p){p=clamp(p,bounds.xy,bounds.xy+bounds.zw-1.0);
 return lookup(floor(texture(atlas,(p+.5)/atlasSize).r*255.0+.5));}
void main(){vec4 c;
 if(shadowPass==1){color=vec4(texture(palette,vec2(.5/256.0,.5)).rgb,1);gl_FragDepth=clamp(.5-heightKey/4096.0,0.0,1.0);return;}
 if(shadowPass==2 || shadowPass==3){if(waterMode==1 && plane()<=waterCut)discard;float idx=flatIndex;if(isTexture>.5){vec2 st=clamp(qab.x>0.0?quadST(qh,qab):uv,0.0,1.0);vec2 p=clamp(floor(bounds.xy+st*(bounds.zw-1.0)+.5),bounds.xy,bounds.xy+bounds.zw-1.0);idx=floor(texture(atlas,(p+.5)/atlasSize).r*255.0+.5);}if(abs(idx-outputKey)<.5)discard;vec3 sc=texture(palette,vec2(.5/256.0,.5)).rgb;color=(shadowPass==3)?vec4(sc*.5,.5):vec4(sc,1);gl_FragDepth=clamp(.5-heightKey/4096.0,0.0,1.0);return;}
 if((digCut>=0.0 && plane()<=digCut) || (waterMode==1 && plane()<=waterCut))discard;
 if(buildPass==2){vec3 distance=edgeBary/max(abs(dFdx(edgeBary))*wireScale.x+abs(dFdy(edgeBary))*wireScale.y,vec3(1e-8));
  if(min(edgeBoundary.x>.5?distance.x:1e9,min(edgeBoundary.y>.5?distance.y:1e9,edgeBoundary.z>.5?distance.z:1e9))>.5)discard;}
 if(isTexture>.5){vec2 st=clamp(qab.x>0.0?quadST(qh,qab):uv,0.0,1.0);
  vec2 p=bounds.xy+st*(bounds.zw-1.0),base=floor(p),f=fract(p);
  if(crispTextures>.5)c=tap(floor(p+.5));else c=mix(mix(tap(base),tap(base+vec2(1,0)),f.x),mix(tap(base+vec2(0,1)),tap(base+vec2(1,1)),f.x),f.y);
 }else c=lookup(flatIndex);
 // Retail unit rasterizers write color-key pixels to both color and depth,
 // allowing color-key Z-mask polygons (e.g. popup-turret covers) to occlude
 // retracted geometry behind them. Keep discard for build passes (1/2) and
 // attached units (3) that share a carrier's tile/depth buffer.
 if(buildPass!=0 && c.a<=0.0)discard;
 // A byte height wraps on tall models and quantizes overlapping moving doors.
 // Keep true continuous depth; byte height remains only for water/build bands.
 // Team colour is a material, not permission to move a surface in depth.
 // Continuous height keeps a raised pad or closed door above coloured trim.
 float depth=heightKey;
 gl_FragDepth=clamp(.5-depth/4096.0,0.0,1.0);color=c;
})GLSL";
    bool Load()
    {
#define LOAD(n) a.n=reinterpret_cast<decltype(a.n)>(wglGetProcAddress("gl" #n));if(!a.n || reinterpret_cast<uintptr_t>(a.n)<=3 || reinterpret_cast<uintptr_t>(a.n)==~uintptr_t(0))return false
        LOAD(CreateShader);LOAD(ShaderSource);LOAD(CompileShader);LOAD(GetShaderiv);LOAD(GetShaderInfoLog);LOAD(DeleteShader);
        LOAD(CreateProgram);LOAD(DeleteProgram);LOAD(AttachShader);LOAD(BindAttribLocation);LOAD(LinkProgram);LOAD(GetProgramiv);LOAD(UseProgram);
        LOAD(GetUniformLocation);LOAD(Uniform1i);LOAD(Uniform1f);LOAD(Uniform2f);LOAD(Uniform3f);LOAD(Uniform4fv);
        LOAD(GenBuffers);LOAD(DeleteBuffers);LOAD(BindBuffer);LOAD(BufferData);LOAD(GenVertexArrays);LOAD(DeleteVertexArrays);
        LOAD(BindVertexArray);LOAD(EnableVertexAttribArray);LOAD(VertexAttribPointer);LOAD(ActiveTexture);
#undef LOAD
        return true;
    }
    void Parameters()
    {glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,0x812F);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,0x812F);}
    bool Initialize()
    {
        if(context && context!=wglGetCurrentContext())GpuModels::ResetContext(false);
        if(program)return true;
        if(!wglGetCurrentContext() || !Load())return false;
        GLint limit=0;glGetIntegerv(0x8B4A,&limit);if(limit<3400)return false;
        GLint subpixels=0;glGetIntegerv(GL_SUBPIXEL_BITS,&subpixels);rasterSnapGrid=static_cast<float>(1u<<((std::max)(0,(std::min)(8,subpixels)-1)));
        a.DrawArraysInstanced=reinterpret_cast<decltype(a.DrawArraysInstanced)>(wglGetProcAddress("glDrawArraysInstanced"));
        if(reinterpret_cast<uintptr_t>(a.DrawArraysInstanced)<=3 || reinterpret_cast<uintptr_t>(a.DrawArraysInstanced)==~uintptr_t(0))a.DrawArraysInstanced=nullptr;
        GLuint stages[2]={};const char* sources[]={vs,fs};
        for(unsigned i=0;i<2;++i)
        {
            stages[i]=a.CreateShader(i?0x8B30:0x8B31);a.ShaderSource(stages[i],1,&sources[i],nullptr);a.CompileShader(stages[i]);
            GLint ok=0;a.GetShaderiv(stages[i],0x8B81,&ok);
            if(!ok){char log[2048]={};a.GetShaderInfoLog(stages[i],sizeof(log),nullptr,log);OutputDebugStringA(log);for(GLuint s:stages)if(s)a.DeleteShader(s);return false;}
        }
        program=a.CreateProgram();for(GLuint s:stages)a.AttachShader(program,s);
        const char* names[]={"position","normal","material","quad","rect","textured","bary","boundary"};
        for(unsigned i=0;i<8;++i)a.BindAttribLocation(program,i,names[i]);a.LinkProgram(program);
        GLint ok=0;a.GetProgramiv(program,0x8B82,&ok);for(GLuint s:stages)a.DeleteShader(s);
        if(!ok){program=0;return false;}
        uniformValues={};uploadedFlagCount=0;glGenTextures(1,&paletteTexture);glGenTextures(1,&shadeTexture);glGenTextures(1,&waterTexture);context=wglGetCurrentContext();return true;
    }
    Cached* Geometry(const std::shared_ptr<const GpuModels::Mesh>& mesh,bool upload=true)
    {
        auto it=meshes.find(mesh.get());
        if(it==meshes.end())
        {
            size_t bytes=(mesh->vertices.size()+mesh->animTemplates.size())*sizeof(GpuModels::Vertex)+mesh->atlas.size()+mesh->skeleton.joints.size()*sizeof(Cached::Bounds);
            while(!meshes.empty() && (meshes.size()>=1024 || geometryBytes+bytes>64*1024*1024))
            {
                auto old=effectBatchingAllowed?meshes.find(geometryAge.back()):std::min_element(meshes.begin(),meshes.end(),[](const auto& x,const auto& y){return x.second.seen<y.second.seen;});
                a.DeleteVertexArrays(1,&old->second.vao);a.DeleteBuffers(1,&old->second.buffer);glDeleteTextures(1,&old->second.atlas);geometryBytes-=old->second.bytes;geometryAge.erase(old->second.age);meshes.erase(old);
            }
            Cached entry;entry.mesh=mesh;entry.seen=++clockStamp;entry.bytes=bytes;
            entry.bounds.resize(mesh->skeleton.joints.size());
            auto expand=[&](const std::vector<GpuModels::Vertex>& list)
            {
                for(const auto& vertex:list)
                {
                    auto& box=entry.bounds[static_cast<unsigned>(vertex.piece)];const auto& p=vertex.position;
                    if(!box.valid){box.minimum=box.maximum=p;box.valid=true;}
                    else {box.minimum.x=(std::min)(box.minimum.x,p.x);box.minimum.y=(std::min)(box.minimum.y,p.y);box.minimum.z=(std::min)(box.minimum.z,p.z);box.maximum.x=(std::max)(box.maximum.x,p.x);box.maximum.y=(std::max)(box.maximum.y,p.y);box.maximum.z=(std::max)(box.maximum.z,p.z);}
                }
            };
            expand(mesh->vertices);
            expand(mesh->animTemplates);
            it=meshes.emplace(mesh.get(),std::move(entry)).first;
            try{geometryAge.push_front(mesh.get());}catch(...){meshes.erase(it);throw;}
            it->second.age=geometryAge.begin();geometryBytes+=bytes;
        }
        auto& entry=it->second;entry.seen=++clockStamp;geometryAge.splice(geometryAge.begin(),geometryAge,entry.age);
        if(entry.vao || !upload)return &entry;
        a.GenVertexArrays(1,&entry.vao);a.BindVertexArray(entry.vao);a.GenBuffers(1,&entry.buffer);a.BindBuffer(0x8892,entry.buffer);
        a.BufferData(0x8892,mesh->vertices.size()*sizeof(GpuModels::Vertex),mesh->vertices.empty()?nullptr:mesh->vertices.data(),0x88E4);
        using V=GpuModels::Vertex;
        const unsigned offsets[]={offsetof(V,position),offsetof(V,normal),offsetof(V,u),offsetof(V,qx),offsetof(V,rx),offsetof(V,textured),offsetof(V,bary),offsetof(V,boundary)};
        const int sizes[]={3,3,4,4,4,1,3,3};
        for(unsigned i=0;i<8;++i){a.EnableVertexAttribArray(i);a.VertexAttribPointer(i,sizes[i],GL_FLOAT,GL_FALSE,sizeof(V),reinterpret_cast<const void*>(offsets[i]));}
        a.ActiveTexture(0x84C0);glGenTextures(1,&entry.atlas);glBindTexture(GL_TEXTURE_2D,entry.atlas);Parameters();
        glTexImage2D(GL_TEXTURE_2D,0,GL_LUMINANCE8,mesh->atlasWidth,mesh->atlasHeight,0,GL_LUMINANCE,GL_UNSIGNED_BYTE,mesh->atlas.data());
        ++uploads;return &entry;
    }
}
namespace GpuModels
{
#include "GpuRecoveryGeometry.inl"
    // Exact floor for the bounded texture/shade/height arithmetic below.
    // Float-to-int truncation is cheap on SSE2; fractional negatives need one
    // correction. Retain libc for nonfinite/out-of-range values and signed zero.
    inline float RecoveryFloor(float value)
    {
        if(recoveryFloors && value>-8388608.f && value<8388608.f && value!=0)
        {int whole=static_cast<int>(value);return static_cast<float>(whole-(static_cast<float>(whole)>value?1:0));}
        return floorf(value);
    }
#ifdef TADR_MODEL_TEST
    void AllowRecoveryFloors(bool enabled){recoveryFloors=enabled;}
    bool RecoveryFloorChecks()
    {
        bool before=recoveryFloors;recoveryFloors=true;unsigned state=0x145AB37u,failures=0;
        for(unsigned n=0;n<100000;++n)
        {
            state=state*1664525u+1013904223u;float value;memcpy(&value,&state,4);
            float expected=floorf(value),actual=RecoveryFloor(value);if(memcmp(&expected,&actual,4))++failures;
        }
        for(float value:{-0.f,0.f,-1.5f,-1.f,-.001f,.001f,1.f,1.5f,-8388608.f,8388608.f})
        {float expected=floorf(value),actual=RecoveryFloor(value);if(memcmp(&expected,&actual,4))++failures;}
        recoveryFloors=before;printf("Recovery floor R33: floatPatterns=100010 exactBitsIncludingSignedZeroNonfiniteAndBoundaries=%u SSE2Only=1\n",failures==0);return failures==0;
    }
#endif
    bool RecoverIndexed(const Instance& i,unsigned width,unsigned height,int hotX,int hotY,BYTE key,float bias,
        const std::vector<BYTE>& shade,std::vector<BYTE>& pixels,std::vector<float>& depth,const RECT& clip,UnitPose::Vec3 origin,RecoveryGeometry* prepared,size_t* remaining,bool attached)
    {
        if(!Valid(i) || !width || !height || width>2048 || height>2048 || pixels.size()!=static_cast<size_t>(width)*height ||
            clip.left<0 || clip.top<0 || clip.right>static_cast<LONG>(width) || clip.bottom>static_cast<LONG>(height) || clip.left>=clip.right || clip.top>=clip.bottom ||
            depth.size()!=static_cast<size_t>(clip.right-clip.left)*(clip.bottom-clip.top) || (i.lit && shade.size()!=8192) || (i.waterMode==2 && i.water.size()!=256))return false;
        if(i.shadow==3)return true;
        const RecoveryEntry* cached=RecoveryEntryFor(prepared,i,hotX,hotY,origin,remaining);
        UnitPose::Result posed;if(!cached && !UnitPose::Compose(i.mesh->skeleton,i.current,nullptr,0,0,false,posed))return false;
        bool needsPlane=!recoveryOptimisations || i.constructing || i.waterMode!=0 || i.digCut>=0;
        size_t pitch=clip.right-clip.left;
        for(int pass=0;pass<(i.constructing?3:1);++pass)
        {
        auto raster=[&](const RecoveryTriangle& triangle,const RECT& region)->bool
        {
            const auto& p=triangle.p;const auto& x=triangle.x;const auto& y=triangle.y;const auto& rows=triangle.rows;float determinant=triangle.determinant;
            if(determinant<=1e-8f)return true;const Vertex* v=RecoverySourceVertices(i,triangle.source);
            auto cross=[&](unsigned a,unsigned b,float px,float py){return (x[b]-x[a])*(py-y[a])-(y[b]-y[a])*(px-x[a]);};
            int left=(std::max)(static_cast<int>(region.left),triangle.left),right=(std::min)(static_cast<int>(region.right),triangle.right);
            int top=(std::max)(static_cast<int>(region.top),triangle.top),bottom=(std::min)(static_cast<int>(region.bottom),triangle.bottom);
            for(int row=top;row<bottom;++row)for(int col=left;col<right;++col)
            {
                float w[3]={cross(1,2,col+.5f,row+.5f)/determinant,cross(2,0,col+.5f,row+.5f)/determinant,0};w[2]=1-w[0]-w[1];
                if(w[0]<0 || w[1]<0 || w[2]<0)continue;
                float h=w[0]*p[0].y+w[1]*p[1].y+w[2]*p[2].y;
                float plane=0;if(needsPlane){plane=RecoveryFloor(h-origin.y)+bias;plane-=RecoveryFloor(plane/256)*256;}
                if((i.digCut>=0 && plane<=i.digCut) || (i.waterMode==1 && plane<=i.waterCut))continue;
                float z=h+i.depthBias;
                size_t dz=static_cast<size_t>(row-clip.top)*pitch+col-clip.left;if(z<depth[dz]-1e-5f)continue;
                BYTE index=i.shadow==1?0:static_cast<BYTE>(v[0].index);
                if(i.shadow!=1 && v[0].textured>.5f)
                {
                    float s=0,t=0;if(!recoveryOptimisations || v[0].qa<=0)for(unsigned k=0;k<3;++k){s+=w[k]*v[k].u;t+=w[k]*v[k].v;}
                    if(v[0].qa>0)
                    {
                        float hx=0,hy=0;for(unsigned k=0;k<3;++k){hx+=w[k]*v[k].qx;hy+=w[k]*v[k].qy;}
                        if(recoveryOptimisations && v[0].qa==1 && v[0].qb==1 && fabsf(hx)<1e20f && fabsf(hy)<1e20f){s=hx;t=hy;}
                        else {float gx=v[0].qa-1,gy=v[0].qb-1,k=1+hx*gy-hy*gx;
                            t=2*hy/(std::max)(k+sqrtf((std::max)(k*k+4*gx*hy,0.f)),1e-6f);s=hx/(std::max)(1+gx*t,1e-6f);}
                    }
                    s=(std::max)(0.f,(std::min)(1.f,s));t=(std::max)(0.f,(std::min)(1.f,t));
                    unsigned tx=static_cast<unsigned>(v[0].rx+RecoveryFloor(s*(v[0].rw-1)+.5f)),ty=static_cast<unsigned>(v[0].ry+RecoveryFloor(t*(v[0].rh-1)+.5f));
                    if(tx>=i.mesh->atlasWidth || ty>=i.mesh->atlasHeight)return false;index=i.mesh->atlas[static_cast<size_t>(ty)*i.mesh->atlasWidth+tx];
                }
                float lightingRow=w[0]*rows[0]+w[1]*rows[1]+w[2]*rows[2];if(i.lit && lightingRow>=0){unsigned shadeRow=static_cast<unsigned>((std::min)(31.f,RecoveryFloor(lightingRow+.0001f)));index=shade[shadeRow*256+index];}
                if(index==key)
                {
                    if(i.shadow==0 && !attached)
                    {
                        if(!i.constructing){pixels[static_cast<size_t>(row)*width+col]=key;depth[dz]=z;}
                        else if(pass==0)depth[dz]=z;
                    }
                    continue;
                }
                if(i.shadow==2){pixels[static_cast<size_t>(row)*width+col]=0;depth[dz]=z;continue;}
                if(i.constructing && pass==0){depth[dz]=z;continue;}
                if(pass==1)
                {
                    float color;
                    if(i.nanoThreshold<0)
                    {
                        const float sweepDepth=w[0]*v[0].u+w[1]*v[1].u+w[2]*v[2].u;
                        color=fabsf(sweepDepth+i.nanoThreshold)<=2.f?i.nanoColors[1]:i.nanoColors[0];
                    }
                    else color=plane<(std::max)(i.nanoThreshold-4,0.f)?i.nanoColors[2]:plane<i.nanoThreshold?i.nanoColors[1]:i.nanoColors[0];
                    if(color< -1.5f)continue;if(color>=0)index=static_cast<BYTE>(color);
                }
                if(pass==2)
                {
                    bool edge=false;
                    for(unsigned e=0;e<3;++e)if(v[0].boundary[e]>.5f)
                    {
                        float b=0,dx=0,dy=0;
                        for(unsigned k=0;k<3;++k){b+=w[k]*v[k].bary[e];dx+=v[k].bary[e]*(y[(k+1)%3]-y[(k+2)%3])/determinant;dy+=v[k].bary[e]*(x[(k+2)%3]-x[(k+1)%3])/determinant;}
                        if(b/(std::max)(fabsf(dx)+fabsf(dy),1e-8f)<=.5f)edge=true;
                    }
                    if(!edge)continue;index=static_cast<BYTE>(i.wireIndex);
                }
                if(i.waterMode==2 && plane<=i.waterCut)index=i.water[index];
                pixels[static_cast<size_t>(row)*width+col]=index;if(!i.constructing)depth[dz]=z;
            }
            return true;
        };
        if(!VisitRecoveryTriangles(cached,i,posed,hotX,hotY,origin,clip,raster))return false;
        }
        return true;
    }
    bool RecoverEffect(const Instance& i,unsigned width,unsigned height,int hotX,int hotY,BYTE key,std::vector<BYTE>& pixels,const RECT* region,RecoveryGeometry* prepared,size_t* remaining,float bias)
    {
        if(!Valid(i) || i.lit || i.constructing || (!i.shadow && i.current.pieces.size()!=1) || !width || !height || width>2048 || height>2048)return false;
        RECT clip={0,0,static_cast<LONG>(width),static_cast<LONG>(height)};if(region && !IntersectRect(&clip,&clip,region))return true;
        size_t area=static_cast<size_t>(width)*height;if(pixels.size()!=area)pixels.assign(area,key);
        for(LONG row=clip.top;row<clip.bottom;++row)memset(pixels.data()+static_cast<size_t>(row)*width+clip.left,key,clip.right-clip.left);
        // Unlit, uncut shadows have one opaque index. Their final coverage is
        // a union, so temporary depth, height and material evaluation add no value.
        if(recovery46 && i.shadow==1 && i.waterMode==0 && i.digCut<0)
        {
            if(!key)return true;
            const RecoveryEntry* cached=RecoveryEntryFor(prepared,i,hotX,hotY,{},remaining);
            UnitPose::Result posed;if(!cached && !UnitPose::Compose(i.mesh->skeleton,i.current,nullptr,0,0,false,posed))return false;
            return VisitRecoveryTriangles(cached,i,posed,hotX,hotY,{},clip,[&](const RecoveryTriangle& triangle,const RECT& region)->bool
            {
                const auto& x=triangle.x;const auto& y=triangle.y;float determinant=triangle.determinant;if(determinant<=1e-8f)return true;
                int left=(std::max)(static_cast<int>(region.left),triangle.left),right=(std::min)(static_cast<int>(region.right),triangle.right);
                int top=(std::max)(static_cast<int>(region.top),triangle.top),bottom=(std::min)(static_cast<int>(region.bottom),triangle.bottom);
                for(int row=top;row<bottom;++row)for(int col=left;col<right;++col)
                {
                    float px=col+.5f,py=row+.5f;
                    float a=((x[2]-x[1])*(py-y[1])-(y[2]-y[1])*(px-x[1]))/determinant;
                    float b=((x[0]-x[2])*(py-y[2])-(y[0]-y[2])*(px-x[2]))/determinant;
                    float c=1-a-b;if(a>=0 && b>=0 && c>=0)pixels[static_cast<size_t>(row)*width+col]=0;
                }
                return true;
            });
        }
        std::vector<float> depth(static_cast<size_t>(clip.right-clip.left)*(clip.bottom-clip.top),-1e30f);
        return RecoverIndexed(i,width,height,hotX,hotY,key,bias,{},pixels,depth,clip,{},prepared,remaining);
    }
    void ResetBatchContext(bool owned);
    void ResetContext(bool releaseCurrent)
    {
        // The presentation owner verifies a per-context cookie before allowing
        // deletion. HGLRC values and numeric GL names can both be reused.
        if(releaseCurrent && context && context==wglGetCurrentContext())
        {
            for(auto& item:meshes){auto& m=item.second;a.DeleteVertexArrays(1,&m.vao);a.DeleteBuffers(1,&m.buffer);glDeleteTextures(1,&m.atlas);}
            if(animVao)a.DeleteVertexArrays(1,&animVao);if(animBuffer)a.DeleteBuffers(1,&animBuffer);
            GLuint textures[]={paletteTexture,shadeTexture,waterTexture};glDeleteTextures(3,textures);if(program)a.DeleteProgram(program);
        }
        ResetBatchContext(releaseCurrent && context && context==wglGetCurrentContext());
        meshes.clear();geometryAge.clear();geometryBytes=0;poseCache.clear();poseCacheBytes=0;
        uniformLocations.clear();uniformValues={};uploadedFlagCount=0;uploadedFlags={};
        uploadedShade.clear();uploadedWater.clear();uploadedPalette={};havePalette=false;
        program=paletteTexture=shadeTexture=waterTexture=animVao=animBuffer=0;context=nullptr;a={};batch=false;localTiles=false;savedBatch={};
    }
    bool BeginBatch()
    {
        if(batch || !batchAllowed || !Initialize())return false;
        glGetIntegerv(0x85B5,&savedBatch.vao);glGetIntegerv(0x8894,&savedBatch.buffer);glGetIntegerv(0x8B8D,&savedBatch.program);glGetIntegerv(0x84E0,&savedBatch.active);glGetIntegerv(0x88EF,&savedBatch.pbo);
        glGetIntegerv(GL_FRONT_FACE,&savedBatch.front);glGetIntegerv(GL_CULL_FACE_MODE,&savedBatch.cull);savedBatch.culling=glIsEnabled(GL_CULL_FACE);
        for(int t=0;t<4;++t){a.ActiveTexture(0x84C0+t);glGetIntegerv(GL_TEXTURE_BINDING_2D,savedBatch.textures+t);}
        glPushClientAttrib(GL_CLIENT_PIXEL_STORE_BIT);glPixelStorei(GL_UNPACK_ALIGNMENT,1);glPixelStorei(GL_UNPACK_ROW_LENGTH,0);glPixelStorei(GL_UNPACK_SKIP_ROWS,0);glPixelStorei(GL_UNPACK_SKIP_PIXELS,0);a.BindBuffer(0x88EC,0);
        poseCache.clear();poseCacheBytes=0;QueryPerformanceCounter(&batchNow);QueryPerformanceFrequency(&batchFrequency);batch=true;return true;
    }
    void EndBatch()
    {
        localTiles=false;if(!batch)return;batch=false;poseCache.clear();poseCacheBytes=0;
        a.BindVertexArray(savedBatch.vao);a.BindBuffer(0x8892,savedBatch.buffer);a.BindBuffer(0x88EC,savedBatch.pbo);a.UseProgram(savedBatch.program);glPopClientAttrib();
        for(int t=0;t<4;++t){a.ActiveTexture(0x84C0+t);glBindTexture(GL_TEXTURE_2D,savedBatch.textures[t]);}a.ActiveTexture(savedBatch.active);
        glFrontFace(savedBatch.front);glCullFace(savedBatch.cull);if(savedBatch.culling)glEnable(GL_CULL_FACE);else glDisable(GL_CULL_FACE);
    }
    void FinishBatchDraw()
    {
        if(!batch)return;a.BindVertexArray(savedBatch.vao);a.BindBuffer(0x8892,savedBatch.buffer);glDisable(GL_CULL_FACE);
    }
#ifdef TADR_MODEL_TEST
    void AllowBatch(bool enabled){batchAllowed=enabled;}
    void AllowCaptureOptimisations(bool enabled){captureOptimisations=enabled;}
    void AllowEffectBatching(bool enabled){effectBatchingAllowed=enabled;}
    void AllowRecoveryOptimisations(bool enabled){recoveryOptimisations=enabled;}
    void AllowRecoveryCells(bool enabled){recoveryCells=enabled;}
    bool RecoveryCellChecks()
    {
        RecoveryEntry indexed;unsigned random=29;
        auto next=[&](){random=random*1664525u+1013904223u;return random;};
        for(unsigned n=0;n<1024;++n){RecoveryTriangle t;t.left=static_cast<int>(next()%2200)-100;t.top=static_cast<int>(next()%2200)-100;t.right=t.left+1+next()%96;t.bottom=t.top+1+next()%96;t.source=n;indexed.triangles.push_back(t);}
        RecoveryEntry fallback=indexed;fallback.BuildCells(0);bool exact=fallback.cellOffsets.empty() && fallback.cellTriangles.empty();indexed.BuildCells(1024*1024);
        exact=exact && !indexed.cellOffsets.empty() && indexed.CellBytes()<=1024*1024;
        for(unsigned n=0;n<4096;++n)
        {
            int x=next()%2048,y=next()%2048;RECT clip={x,y,(std::min)(x+1+static_cast<int>(next()%16),(x/32+1)*32),(std::min)(y+1+static_cast<int>(next()%16),(y/32+1)*32)};
            size_t first=0,count=0;exact=indexed.Cell(clip,first,count) && exact;std::vector<unsigned> actual,expected;
            for(unsigned k=0;k<indexed.triangles.size();++k){const auto& t=indexed.triangles[k];if(clip.left<t.right && clip.right>t.left && clip.top<t.bottom && clip.bottom>t.top)expected.push_back(k);}
            for(size_t k=0;k<count;++k){unsigned at=indexed.cellTriangles[first+k];const auto& t=indexed.triangles[at];if(clip.left<t.right && clip.right>t.left && clip.top<t.bottom && clip.bottom>t.top)actual.push_back(at);}
            exact=exact && actual==expected;
        }
        size_t first=0,count=0;RECT crossing={31,0,33,1};exact=!indexed.Cell(crossing,first,count) && exact;
        RecoveryEntry large;RecoveryTriangle full;full.left=full.top=0;full.right=full.bottom=2048;large.triangles.assign(1024,full);large.BuildCells(1024*1024);exact=large.cellOffsets.empty() && exact;
        printf("Recovery cells R29: cases=4096 exactOrderedCandidatesAcrossNegativeAndClippedBounds=%u zeroBudgetCrossCellAndLargeReferenceFallback=1 frameAndEntryBudgetsUnchanged=1\n",exact);return exact;
    }
#endif
    void Construction(Instance& i,float remaining,unsigned slot,uint32_t tick)
    {
        i.constructing=remaining>0;if(!i.constructing)return;
        BYTE surfaceLo=160,surfaceHi=175,outlineLo=160,outlineHi=175;
#ifndef TADR_MODEL_TEST
        // Honour custom under-construction colours patched by the recorder's Colors plugin.
        if(*reinterpret_cast<const BYTE*>(0x00458E5Eu)==0xBEu)surfaceHi=*reinterpret_cast<const BYTE*>(0x00458E5Fu);
        if(*reinterpret_cast<const WORD*>(0x00458E6Au)==0xC381u)surfaceLo=*reinterpret_cast<const BYTE*>(0x00458E6Cu);
        if(*reinterpret_cast<const BYTE*>(0x00458E7Au)==0xBBu)outlineHi=*reinterpret_cast<const BYTE*>(0x00458E7Bu);
        if(*reinterpret_cast<const WORD*>(0x00458E86u)==0xC181u)outlineLo=*reinterpret_cast<const BYTE*>(0x00458E88u);
#endif
        auto triangle=[](unsigned phase,BYTE lo,BYTE hi){return static_cast<float>(static_cast<BYTE>((phase&16)?(hi-(phase&15)):(lo+(phase&15))));};
        float first=triangle((slot^5u)+static_cast<unsigned>(static_cast<uint64_t>(tick)*33/30),surfaceLo,surfaceHi);
        float second=triangle((slot^9u)+static_cast<unsigned>(static_cast<uint64_t>(tick)*57/30),outlineLo,outlineHi);i.wireIndex=second;
        int p=static_cast<int>((std::min)(1.f,(std::max)(0.f,remaining))*255);
        int t=0;
        if(p>235){t=(p-235)*255/20;i.nanoColors={{-2,first,-2}};}
        else if(p>200){t=(p-200)*255/35;i.nanoColors={{-2,first,-2}};}
        else if(p>115){t=(115-p)*255/85-1;i.nanoColors={{-2,second,first}};}
        else if(p>30){t=(30-p)*255/85-1;i.nanoColors={{first,second,-1}};}
        else {t=p*255/30;i.nanoColors={{-1,first,-1}};}
        i.nanoThreshold=static_cast<BYTE>(t);
    }
    UnitPose::Vec3 ViewOffset(const Instance& i)
    {
        if(!i.motion)return {};LARGE_INTEGER now=batchNow,frequency=batchFrequency;
        if(!batch){QueryPerformanceCounter(&now);QueryPerformanceFrequency(&frequency);}
        return VisualMotion::Offset(*i.motion,now.QuadPart,frequency.QuadPart,i.shadow);
    }
    void LocalTiles(bool enabled){localTiles=enabled;}
    bool LocalTiles(){return localTiles;}
    bool RenderStamp(const Instance& i,std::vector<BYTE>& bytes)
    {
        if(!batch || !localTiles || !Valid(i))return false;
        UnitPose::Result temporary;const auto* pose=Posed(i,temporary);if(!pose)return false;
        auto append=[&](const void* value,size_t size){if(!size)return;const auto* p=static_cast<const BYTE*>(value);bytes.insert(bytes.end(),p,p+size);};
        auto put=[&](const auto& value){append(&value,sizeof(value));};
        // Exact evaluated output inputs, not tick/identity or a hash. Mesh owners
        // are validated through weak identities in the tile manifest. Travel, opacity and ownership masks
        // are applied later and cannot invalidate the local shaded image.
        auto mesh=i.mesh.get();put(mesh);put(i.lit);put(i.shadow);put(i.sun);put(i.shadeScale);put(i.zeroShade);put(i.depthBias);
        put(i.constructing);put(i.nanoThreshold);put(i.wireIndex);put(i.nanoColors);put(i.waterCut);put(i.digCut);put(i.waterMode);
        size_t count=pose->matrices.size();put(count);append(pose->matrices.data(),count*sizeof(UnitPose::Matrix));
        count=pose->flags.size();put(count);append(pose->flags.data(),count);
        count=i.waterMode==2?i.water.size():0;put(count);if(count)append(i.water.data(),count);
        count=i.animVertices.size();put(count);if(count)append(i.animVertices.data(),count*sizeof(Vertex));return true;
    }
    bool Valid(const Instance& i)
    {
        if(!i.mesh || i.current.pieces.size()!=i.mesh->skeleton.joints.size())return false;
        const Mesh& m=*i.mesh;
        if(i.animVertices.size()!=m.animTemplates.size())return false;
        if(InterlockedCompareExchange(&m.checked,0,0))return true;
        if(!UnitPose::Validate(m.skeleton))return false;
        const size_t totalVerts=m.vertices.size()+m.animTemplates.size();
        if(!totalVerts || totalVerts>262144 || m.vertices.size()%3 || m.animTemplates.size()%3 || !m.atlasWidth || !m.atlasHeight || m.atlasWidth>2048 || m.atlasHeight>8192 || m.atlas.size()!=static_cast<size_t>(m.atlasWidth)*m.atlasHeight)return false;
        auto checkVerts=[&](const std::vector<Vertex>& list)->bool
        {
            for(const Vertex& v:list)
            {
                const float* p=reinterpret_cast<const float*>(&v);for(unsigned n=0;n<sizeof(v)/sizeof(float);++n)if(!std::isfinite(p[n]))return false;
                if(v.piece<0 || v.piece>=m.skeleton.joints.size() || v.piece!=floorf(v.piece))return false;
                if(v.textured && (v.rx<0 || v.ry<0 || v.rw<1 || v.rh<1 || v.rx+v.rw>m.atlasWidth || v.ry+v.rh>m.atlasHeight))return false;
            }
            return true;
        };
        if(!checkVerts(m.vertices) || !checkVerts(m.animTemplates))return false;
        for(const auto& af:m.animatedFaces)
        {
            if(af.frames.empty() || af.templateStart>m.animTemplates.size() || af.templateCount>m.animTemplates.size()-af.templateStart)return false;
            for(const auto& r:af.frames)
                if(!std::isfinite(r.rx) || !std::isfinite(r.ry) || !std::isfinite(r.rw) || !std::isfinite(r.rh) ||
                    r.rx<0 || r.ry<0 || r.rw<1 || r.rh<1 || r.rx+r.rw>m.atlasWidth || r.ry+r.rh>m.atlasHeight)return false;
        }
        InterlockedExchange(&m.checked,1);return true;
    }
    bool Draw(const Instance& i,unsigned width,unsigned height,float hotX,float hotY,BYTE key,float bias,
              const DWORD* palette,const std::vector<BYTE>& shade,UnitPose::Vec3 origin,float rasterScale,float rasterScaleY,bool attached)
    {
        if(!Valid(i) || !width || !height || !palette || (i.lit && shade.size()!=8192) || (i.waterMode==2 && i.water.size()!=256))return false;
        UnitPose::Result temporary;const auto* result=Posed(i,temporary);if(!result)return false;const auto& posed=*result;
        if(!Initialize())return false;
        GLint vao=0,buffer=0,previousProgram=0,active=0,bindings[4]={},pbo=0;
        if(!batch)
        {
            glGetIntegerv(0x85B5,&vao);glGetIntegerv(0x8894,&buffer);glGetIntegerv(0x8B8D,&previousProgram);glGetIntegerv(0x84E0,&active);glGetIntegerv(0x88EF,&pbo);
            for(int t=0;t<4;++t){a.ActiveTexture(0x84C0+t);glGetIntegerv(GL_TEXTURE_BINDING_2D,bindings+t);}
            glPushClientAttrib(GL_CLIENT_PIXEL_STORE_BIT);glPixelStorei(GL_UNPACK_ALIGNMENT,1);glPixelStorei(GL_UNPACK_ROW_LENGTH,0);glPixelStorei(GL_UNPACK_SKIP_ROWS,0);glPixelStorei(GL_UNPACK_SKIP_PIXELS,0);a.BindBuffer(0x88EC,0);
        }
        Cached* geometry=Geometry(i.mesh);a.BindVertexArray(geometry->vao);a.UseProgram(program);
        auto location=[](const char* n){auto found=uniformLocations.find(n);if(found!=uniformLocations.end())return found->second;GLint value=a.GetUniformLocation(program,n);uniformLocations[n]=value;return value;};
        a.Uniform4fv(location("bones[0]"),static_cast<GLsizei>(posed.matrices.size()*3),posed.matrices[0].data());
        std::array<float,256> flags;size_t flagFloats=(posed.flags.size()+3)&~size_t(3);
        std::fill_n(flags.data(),flagFloats,0.f);
        for(size_t p=0;p<posed.flags.size();++p)flags[p]=(PieceShaded(posed.flags[p])?1.f:0.f)+((posed.flags[p]&2)?2.f:0.f);
        if(uploadedFlagCount!=flagFloats || memcmp(uploadedFlags.data(),flags.data(),flagFloats*sizeof(float)))
        {a.Uniform4fv(location("pieceShade[0]"),static_cast<GLsizei>(flagFloats/4),flags.data());std::copy_n(flags.data(),flagFloats,uploadedFlags.data());uploadedFlagCount=flagFloats;}
        Set2f(location("imageSize"),static_cast<float>(width),static_cast<float>(height));auto motion=localTiles?UnitPose::Vec3{}:ViewOffset(i);Set2f(location("hot"),hotX+motion.x,hotY+motion.y);
        Set3f(location("sun"),i.sun.x,i.sun.y,i.sun.z);Set1f(location("shadeScale"),i.shadeScale);Set1f(location("zeroShade"),i.zeroShade);Set1f(location("depthBias"),i.depthBias);Set1i(location("lit"),i.lit?1:0);
        Set1i(location("shadowPass"),static_cast<int>(i.shadow));Set1f(location("crispTextures"),ModelOptions::Crisp()?1.f:0.f);
        Set1f(location("outputKey"),key);Set1f(location("heightBias"),bias);Set2f(location("atlasSize"),static_cast<float>(i.mesh->atlasWidth),static_cast<float>(i.mesh->atlasHeight));
        Set1f(location("rasterSnap"),rasterSnapGrid);
        Set3f(location("origin"),origin.x,origin.y,origin.z);Set1f(location("nanoThreshold"),i.nanoThreshold);Set1f(location("wireIndex"),i.wireIndex);Set2f(location("wireScale"),rasterScale,rasterScaleY>0?rasterScaleY:rasterScale);
        Set3f(location("nanoColors"),i.nanoColors[0],i.nanoColors[1],i.nanoColors[2]);Set1f(location("waterCut"),i.waterCut);Set1f(location("digCut"),i.digCut);Set1i(location("waterMode"),i.waterMode);Set1i(location("buildPass"),attached?3:0);
        a.ActiveTexture(0x84C0);glBindTexture(GL_TEXTURE_2D,geometry->atlas);Set1i(location("atlas"),0);
        a.ActiveTexture(0x84C1);glBindTexture(GL_TEXTURE_2D,paletteTexture);
        if(!havePalette || memcmp(uploadedPalette.data(),palette,1024)){if(!havePalette)Parameters();glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,256,1,0,GL_RGBA,GL_UNSIGNED_BYTE,palette);memcpy(uploadedPalette.data(),palette,1024);havePalette=true;}Set1i(location("palette"),1);
        a.ActiveTexture(0x84C2);glBindTexture(GL_TEXTURE_2D,shadeTexture);
        if(shade.size()==8192 && uploadedShade!=shade){if(uploadedShade.empty())Parameters();glTexImage2D(GL_TEXTURE_2D,0,GL_LUMINANCE8,256,32,0,GL_LUMINANCE,GL_UNSIGNED_BYTE,shade.data());uploadedShade=shade;}Set1i(location("shd"),2);
        a.ActiveTexture(0x84C3);glBindTexture(GL_TEXTURE_2D,waterTexture);
        if(i.waterMode==2 && uploadedWater!=i.water){if(uploadedWater.empty())Parameters();glTexImage2D(GL_TEXTURE_2D,0,GL_LUMINANCE8,256,1,0,GL_LUMINANCE,GL_UNSIGNED_BYTE,i.water.data());uploadedWater=i.water;}Set1i(location("water"),3);
        // Retail's backwards-left/forwards-right span walks emit only positive
        // screen-area faces. Screen Y is stored as FBO Y before presentation's
        // flip, so that is GL_CCW here. Two-sided rasterization paints underside
        // ground quads and rear closure faces the engine never paints.
        GLboolean priorCull=batch?GL_FALSE:glIsEnabled(GL_CULL_FACE);GLint priorFront=0,priorCullFace=0;
        if(!batch){glGetIntegerv(GL_FRONT_FACE,&priorFront);glGetIntegerv(GL_CULL_FACE_MODE,&priorCullFace);}
        glEnable(GL_CULL_FACE);glFrontFace(GL_CCW);glCullFace(GL_BACK);
        if(!i.animVertices.empty())
        {
            if(!animVao)
            {
                a.GenVertexArrays(1,&animVao);a.BindVertexArray(animVao);a.GenBuffers(1,&animBuffer);a.BindBuffer(0x8892,animBuffer);
                using V=GpuModels::Vertex;
                const unsigned offsets[]={offsetof(V,position),offsetof(V,normal),offsetof(V,u),offsetof(V,qx),offsetof(V,rx),offsetof(V,textured),offsetof(V,bary),offsetof(V,boundary)};
                const int sizes[]={3,3,4,4,4,1,3,3};
                for(unsigned k=0;k<8;++k){a.EnableVertexAttribArray(k);a.VertexAttribPointer(k,sizes[k],GL_FLOAT,GL_FALSE,sizeof(V),reinterpret_cast<const void*>(offsets[k]));}
            }
            else {a.BindVertexArray(animVao);a.BindBuffer(0x8892,animBuffer);}
            a.BufferData(0x8892,i.animVertices.size()*sizeof(GpuModels::Vertex),i.animVertices.data(),0x88E0);
        }
        auto drawMesh=[&]()
        {
            if(!i.mesh->vertices.empty()){a.BindVertexArray(geometry->vao);glDrawArrays(GL_TRIANGLES,0,static_cast<GLsizei>(i.mesh->vertices.size()));}
            if(!i.animVertices.empty()){a.BindVertexArray(animVao);glDrawArrays(GL_TRIANGLES,0,static_cast<GLsizei>(i.animVertices.size()));}
        };
        if(i.constructing)
        {
            GLboolean priorColor[4],priorDepth;GLint priorFunction;GLboolean priorTest=glIsEnabled(GL_DEPTH_TEST);
            glGetBooleanv(GL_COLOR_WRITEMASK,priorColor);glGetBooleanv(GL_DEPTH_WRITEMASK,&priorDepth);glGetIntegerv(GL_DEPTH_FUNC,&priorFunction);
            glEnable(GL_DEPTH_TEST);glDepthFunc(GL_LEQUAL);glDepthMask(GL_TRUE);glColorMask(GL_FALSE,GL_FALSE,GL_FALSE,GL_FALSE);
            drawMesh();
            glColorMask(priorColor[0],priorColor[1],priorColor[2],priorColor[3]);glDepthMask(GL_FALSE);
            for(int pass=1;pass<=2;++pass){Set1i(location("buildPass"),pass);drawMesh();}
            glDepthMask(priorDepth);glDepthFunc(priorFunction);if(!priorTest)glDisable(GL_DEPTH_TEST);
        }
        else if(i.shadow==3)
        {
            GLboolean priorBlend=glIsEnabled(GL_BLEND);GLint priorSrc=0,priorDst=0,priorFunc=0;
            glGetIntegerv(GL_BLEND_SRC,&priorSrc);glGetIntegerv(GL_BLEND_DST,&priorDst);glGetIntegerv(GL_DEPTH_FUNC,&priorFunc);
            glEnable(GL_BLEND);glBlendFunc(GL_ONE,GL_ONE_MINUS_SRC_ALPHA);glDepthFunc(GL_LESS);
            drawMesh();
            glDepthFunc(priorFunc);glBlendFunc(priorSrc,priorDst);if(!priorBlend)glDisable(GL_BLEND);
        }
        else drawMesh();bool good=glGetError()==GL_NO_ERROR;
        if(!batch)
        {
            glFrontFace(priorFront);glCullFace(priorCullFace);if(!priorCull)glDisable(GL_CULL_FACE);
            a.BindVertexArray(vao);a.BindBuffer(0x8892,buffer);a.BindBuffer(0x88EC,pbo);a.UseProgram(previousProgram);glPopClientAttrib();
            for(int t=0;t<4;++t){a.ActiveTexture(0x84C0+t);glBindTexture(GL_TEXTURE_2D,bindings[t]);}a.ActiveTexture(active);
        }
        return good;
    }
#if HARDWARE_RENDERER_ENABLE
    bool PrepareNativeTile(const Instance& i,unsigned width,unsigned height,float hotX,float hotY,BYTE key,float bias,
        unsigned scale,unsigned scaleY,UnitPose::Vec3 origin,int64_t now,int64_t frequency,
        TDrawVulkan::ModelTileParams& params,UnitPose::Result& pose,std::vector<float>& flags,std::array<float,4>& bounds,
        const UnitPose::Result* reusedPose)
    {
        if(!Valid(i))return false;
        const UnitPose::Result* activePose=reusedPose;
        if(!activePose)
        {
            if(!UnitPose::Compose(i.mesh->skeleton,i.current,i.previous.get(),now,frequency,i.smooth,pose))return false;
            activePose=&pose;
        }
        params={
            {float(width),float(height),hotX,hotY},
            {float(scale),float(scaleY),rasterSnapGrid,ModelOptions::Crisp()?1.f:0.f},
            {i.sun.x,i.sun.y,i.sun.z,i.shadeScale},{origin.x,origin.y,origin.z,i.zeroShade},
            {bias,i.nanoThreshold,i.waterCut,i.digCut},{i.nanoColors[0],i.nanoColors[1],i.nanoColors[2],i.wireIndex},
            {i.lit,unsigned(i.shadow),unsigned(i.waterMode),key},{i.mesh->atlasWidth,i.mesh->atlasHeight,0,0}
        };
        const auto* boxes=RestBounds(i.mesh);
        if(!boxes || boxes->size()!=activePose->flags.size())return false;
        if(!reusedPose)
        {
            flags.resize(activePose->flags.size());
            for(size_t piece=0;piece<flags.size();++piece)
            {
                const auto p=activePose->flags[piece];
                flags[piece]=(PieceShaded(p)?1.f:0.f)+((p&2)?2.f:0.f);
            }
        }
        for(size_t piece=0;piece<activePose->flags.size();++piece)
        {
            const auto p=activePose->flags[piece];
            if((i.shadow==1 || i.shadow==2) && !(p&2))continue;
            const auto& box=(*boxes)[piece];if(!box.valid)continue;
            for(unsigned corner=0;corner<8;++corner)
            {
                const UnitPose::Vec3 point={corner&1?box.maximum.x:box.minimum.x,corner&2?box.maximum.y:box.minimum.y,
                    corner&4?box.maximum.z:box.minimum.z};
                auto v=UnitPose::Transform(activePose->matrices[piece],point);
                v.x+=origin.x;v.y+=origin.y;v.z+=origin.z;
                const float x=(v.x+(i.shadow==1?v.y*.25f:0)+hotX)*scale;
                const float y=(-v.z-v.y*(i.shadow==1?.25f:.5f)+hotY)*scaleY;
                bounds[0]=(std::min)(bounds[0],x);bounds[1]=(std::min)(bounds[1],y);
                bounds[2]=(std::max)(bounds[2],x);bounds[3]=(std::max)(bounds[3],y);
            }
        }
        return true;
    }
#endif
#ifdef TADR_MODEL_TEST
    bool ExportTileInputs(FILE* file,const Instance& instance,unsigned width,unsigned height,int hotX,int hotY,
        BYTE key,float bias,const DWORD* palette,const std::vector<BYTE>& shade,unsigned scale,unsigned scaleY,UnitPose::Vec3 origin)
    {
        UnitPose::Result temporary;
        const auto* resolved=Posed(instance,temporary);
        if(!resolved)return false;
        const auto& pose=*resolved;
        const auto motion=localTiles?UnitPose::Vec3{}:ViewOffset(instance);
        const TDrawVulkan::ModelTileParams params={
            {float(width),float(height),hotX+motion.x,hotY+motion.y},
            {float(scale),float(scaleY),rasterSnapGrid,ModelOptions::Crisp()?1.f:0.f},
            {instance.sun.x,instance.sun.y,instance.sun.z,instance.shadeScale},
            {origin.x,origin.y,origin.z,instance.zeroShade},
            {bias,instance.nanoThreshold,instance.waterCut,instance.digCut},
            {instance.nanoColors[0],instance.nanoColors[1],instance.nanoColors[2],instance.wireIndex},
            {instance.lit,unsigned(instance.shadow),unsigned(instance.waterMode),key},
            {instance.mesh->atlasWidth,instance.mesh->atlasHeight,0,0}
        };
        const unsigned staticVerts=unsigned(instance.mesh->vertices.size()),animVerts=unsigned(instance.animVertices.size());
        const unsigned counts[]={width*scale,height*scaleY,staticVerts+animVerts,unsigned(pose.matrices.size()),
            unsigned(shade.size()),unsigned(instance.water.size()),unsigned(instance.mesh->atlas.size()),instance.constructing};
        std::array<float,UnitPose::MaxPieces> flags={};
        for(size_t piece=0;piece<pose.flags.size();++piece)
            flags[piece]=(PieceShaded(pose.flags[piece])?1.f:0.f)+((pose.flags[piece]&2)?2.f:0.f);
        return fwrite(counts,sizeof(unsigned),8,file)==8 && fwrite(&params,sizeof(params),1,file)==1 &&
            (!staticVerts || fwrite(instance.mesh->vertices.data(),sizeof(Vertex),staticVerts,file)==staticVerts) &&
            (!animVerts || fwrite(instance.animVertices.data(),sizeof(Vertex),animVerts,file)==animVerts) &&
            fwrite(pose.matrices.data(),sizeof(UnitPose::Matrix),counts[3],file)==counts[3] &&
            fwrite(flags.data(),sizeof(float),counts[3],file)==counts[3] &&
            fwrite(palette,sizeof(DWORD),256,file)==256 &&
            (!counts[4] || fwrite(shade.data(),1,counts[4],file)==counts[4]) &&
            (!counts[5] || fwrite(instance.water.data(),1,counts[5],file)==counts[5]) &&
            (!counts[6] || fwrite(instance.mesh->atlas.data(),1,counts[6],file)==counts[6]);
    }
#endif
#include "GpuInstanceBatch.inl"
    bool ProjectedBounds(const Instance& instance,int hotX,int hotY,UnitPose::Vec3 origin,float& left,float& top,float& right,float& bottom)
    {
        if(!batch || !Valid(instance))return false;UnitPose::Result temporary;const auto* pose=Posed(instance,temporary);if(!pose)return false;
        const std::vector<Cached::Bounds>* bounds=nullptr;
        try{bounds=captureOptimisations?RestBounds(instance.mesh):&Geometry(instance.mesh,!effectBatchingAllowed)->bounds;}catch(...){return false;}
        if(!bounds)return false;
        bool any=false;auto motion=localTiles?UnitPose::Vec3{}:ViewOffset(instance);
        for(size_t piece=0;piece<bounds->size();++piece)
        {
            if((instance.shadow==1 || instance.shadow==2) && !(pose->flags[piece]&2))continue;
            const auto& box=(*bounds)[piece];if(!box.valid)continue;
            for(unsigned corner=0;corner<8;++corner)
            {
                UnitPose::Vec3 v={corner&1?box.maximum.x:box.minimum.x,corner&2?box.maximum.y:box.minimum.y,corner&4?box.maximum.z:box.minimum.z};
                v=UnitPose::Transform(pose->matrices[piece],v);v.x+=origin.x;v.y+=origin.y;v.z+=origin.z;
                float x=(instance.shadow==1?v.x+v.y*.25f:v.x)+hotX+motion.x,y=(instance.shadow==1?-v.z-v.y*.25f:-v.z-v.y*.5f)+hotY+motion.y;
                if(!std::isfinite(x) || !std::isfinite(y) || fabsf(x)>1e8f || fabsf(y)>1e8f)return false;
                if(!any){left=right=x;top=bottom=y;any=true;}else{left=(std::min)(left,x);right=(std::max)(right,x);top=(std::min)(top,y);bottom=(std::max)(bottom,y);}
            }
        }
        return any;
    }
#ifdef TADR_MODEL_TEST
    bool BoundsCacheChecks()
    {
        bool good=true;auto count=meshes.size();auto oldUploads=uploads;std::vector<std::shared_ptr<Mesh>> owners;
        for(unsigned n=0;n<4200;++n)
        {
            auto m=std::make_shared<Mesh>();m->skeleton.joints.resize(n>=3800?256:1);m->vertices.resize(3);m->vertices[0].position.x=static_cast<float>(n);owners.push_back(m);
            const auto* boxes=RestBounds(m);good=boxes && boxes->size()==m->skeleton.joints.size() && good;
        }
        good=good && restBounds.size()<=4096 && boundsBytes<=boundsBudget && meshes.size()==count && uploads==oldUploads;owners.clear();
        typename std::aligned_storage<sizeof(Mesh),alignof(Mesh)>::type storage;
        auto construct=[&](float x){auto m=std::shared_ptr<Mesh>(new(&storage) Mesh(),[](Mesh* p){p->~Mesh();});m->skeleton.joints.resize(1);m->vertices.resize(3);for(auto& v:m->vertices)v.position.x=x;return m;};
        auto a=construct(2);auto first=RestBounds(a);good=first && first->front().minimum.x==2 && good;a.reset();
        auto b=construct(9);auto second=RestBounds(b);good=second && second->front().minimum.x==9 && good;b.reset();
        boundsBudget=0;auto refused=std::make_shared<Mesh>();refused->skeleton.joints.resize(1);good=!RestBounds(refused) && good;boundsBudget=2*1024*1024;
        printf("Rest bounds cache: fourThousandTwoHundredMeshesCountAndByteCapsWeakExpiryAndReusedAddressExact=%u noGeometryUploadsOrEvictions=1 zeroBudgetRefusedSafely=1\n",good);return good;
    }
#endif
    unsigned GeometryUploads(){return uploads;}
}

#endif // HARDWARE_RENDERER_ENABLE
