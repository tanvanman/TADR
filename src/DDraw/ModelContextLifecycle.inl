// Render-thread only. A context's numeric handle and GL names may be recycled.
// Check a private 32-byte texture cookie before deleting names from an old
// namespace. This readback runs only at a session/context boundary, never per frame.
struct CookieState
{
    Api& api;GLint texture=0,pack=0,unpack=0;
    explicit CookieState(Api& a):api(a)
    {
        glGetIntegerv(GL_TEXTURE_BINDING_2D,&texture);glGetIntegerv(0x88ED,&pack);glGetIntegerv(0x88EF,&unpack);
        glPushClientAttrib(GL_CLIENT_PIXEL_STORE_BIT);glPushAttrib(GL_PIXEL_MODE_BIT);
        api.BindBuffer(0x88EB,0);api.BindBuffer(0x88EC,0);
        for(GLenum p:{GL_PACK_ROW_LENGTH,GL_PACK_SKIP_ROWS,GL_PACK_SKIP_PIXELS,GL_UNPACK_ROW_LENGTH,GL_UNPACK_SKIP_ROWS,GL_UNPACK_SKIP_PIXELS})glPixelStorei(p,0);
        glPixelStorei(GL_PACK_ALIGNMENT,1);glPixelStorei(GL_UNPACK_ALIGNMENT,1);
        glPixelStorei(GL_PACK_SWAP_BYTES,0);glPixelStorei(GL_UNPACK_SWAP_BYTES,0);
        glPixelTransferi(GL_MAP_COLOR,0);
        for(GLenum p:{GL_RED_SCALE,GL_GREEN_SCALE,GL_BLUE_SCALE,GL_ALPHA_SCALE})glPixelTransferf(p,1);
        for(GLenum p:{GL_RED_BIAS,GL_GREEN_BIAS,GL_BLUE_BIAS,GL_ALPHA_BIAS})glPixelTransferf(p,0);
    }
    ~CookieState(){glBindTexture(GL_TEXTURE_2D,texture);glPopAttrib();glPopClientAttrib();api.BindBuffer(0x88EB,pack);api.BindBuffer(0x88EC,unpack);}
};
void CreateNamespaceCookie(Renderer& r)
{
    CookieState state(r.api);LARGE_INTEGER now;QueryPerformanceCounter(&now);static DWORD generation=0;
    DWORD seed=now.LowPart^now.HighPart^++generation^GetCurrentProcessId();
    for(auto& word:r.namespaceToken){seed=seed*1664525u+1013904223u;word=seed;}
    glGenTextures(1,&r.namespaceCookie);glBindTexture(GL_TEXTURE_2D,r.namespaceCookie);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,8,1,0,GL_RGBA,GL_UNSIGNED_BYTE,r.namespaceToken.data());
}
bool CurrentNamespace(Renderer& r)
{
    if(!r.context || r.context!=wglGetCurrentContext() || !r.namespaceCookie || !glIsTexture(r.namespaceCookie))return false;
    CookieState state(r.api);glBindTexture(GL_TEXTURE_2D,r.namespaceCookie);GLint width=0,height=0,format=0;
    glGetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_WIDTH,&width);glGetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_HEIGHT,&height);glGetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_INTERNAL_FORMAT,&format);
    if(width!=8 || height!=1 || format!=GL_RGBA8)return false;
    std::array<DWORD,8> value={};glGetTexImage(GL_TEXTURE_2D,0,GL_RGBA,GL_UNSIGNED_BYTE,value.data());return value==r.namespaceToken;
}
void ResetRenderer(Renderer& r)
{
    Api current={};bool owned=false;
    if(r.context && r.context==wglGetCurrentContext() && Load(current)){r.api=current;owned=CurrentNamespace(r);}
    if(owned)
    {
        std::set<GLuint> textures,fbos,depths,programs,buffers,vaos;
        auto image=[&](const Renderer::CachedImage& v){fbos.insert(v.fbo);depths.insert(v.depth);for(GLuint n:{v.color,v.background,v.mask,v.reference})textures.insert(n);};
        for(auto& p:r.images)image(p.second);
        for(auto& v:r.skeletalScratch)image(v);image(r.skeletalLargeScratch);
        for(auto& v:r.shadowScratch)image(v);image(r.shadowLargeScratch);
        for(auto& v:r.textures)textures.insert(v.name);
        for(auto& p:r.materials)for(auto& v:p.second)textures.insert(v.name);
        for(auto& p:r.sprites)textures.insert(p.second.texture);
        for(auto& p:r.effectPages){fbos.insert(p.fbo);textures.insert(p.color);depths.insert(p.depth);}
        for(GLuint n:{r.namespaceCookie,r.blendPalette,r.spriteMask,r.atlasTexture,r.atlasMaskTexture,r.color,r.palette,r.shade,r.reference,r.worldColor,r.worldIndices,r.background,r.mask,r.sourceColor,r.testOutputColor})textures.insert(n);
        for(GLuint n:{r.fbo,r.worldFbo,r.sourceFbo,r.testOutputFbo})fbos.insert(n);
        depths.insert(r.depth);buffers.insert(r.nanoBuffer);vaos.insert(r.nanoVao);
        for(GLuint n:{r.spriteProgram,r.lineProgram,r.atlasProgram,r.program,r.composite,r.indexProgram,r.scaleProgram,r.nanoProgram})programs.insert(n);
        for(GLuint n:textures)if(n)glDeleteTextures(1,&n);
        for(GLuint n:fbos)if(n)r.api.DeleteFramebuffers(1,&n);
        for(GLuint n:depths)if(n)r.api.DeleteRenderbuffers(1,&n);
        for(GLuint n:buffers)if(n)r.api.DeleteBuffers(1,&n);
        for(GLuint n:vaos)if(n)r.api.DeleteVertexArrays(1,&n);
        for(GLuint n:programs)if(n)r.api.DeleteProgram(n);
        if(r.api.DeleteQueries)r.api.DeleteQueries(2,r.queries);
    }
    // Old names in another/dead namespace are deliberately forgotten, never
    // deleted through the new context. Destroying the old context releases them.
    GpuModels::ResetContext(owned);
    r=Renderer();
    Log("CONTEXT R42 reset currentNamespaceOwned=%u retry=nextNativeFrame",owned);
}
