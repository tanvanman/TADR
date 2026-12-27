// Indexed blend tables can give equal RGB colours different opacity. Fit each
// source row against the owned palette, retaining the usual half blend unless
// the measured opacity is substantially closer. Palette quantization remains.
const Renderer::BlendPalette& FittedSpritePalette(Renderer& r,const HardwareFrameBridge::Unit& u)
{
    auto found=std::find_if(r.blendPalettes.begin(),r.blendPalettes.end(),[&](const Renderer::BlendPalette& p){return p.table.lock()==u.blend && !memcmp(p.palette.data(),u.palette,1024);});
    if(found==r.blendPalettes.end())
    {
        Renderer::BlendPalette row;row.table=u.blend;memcpy(row.palette.data(),u.palette,1024);
        const BYTE* pal=reinterpret_cast<const BYTE*>(u.palette);
        for(unsigned src=0;src<256;++src)
        {
            float opacity=.5f;
            if(u.blend && u.blend->size()==65536)
            {
                int64_t numerator=0,denominator=0,errorZero=0,errorHalfFour=0;
                for(unsigned dst=0;dst<256;++dst)for(unsigned channel=0;channel<3;++channel)
                {
                    int source=pal[src*4+channel],target=pal[dst*4+channel],mixed=pal[(*u.blend)[src*256+dst]*4+channel];
                    int span=target-source,change=target-mixed,half=2*mixed-source-target;
                    numerator+=span*change;denominator+=span*span;errorZero+=change*change;errorHalfFour+=half*half;
                }
                if(denominator)
                {
                    double alpha=(std::max)(0.0,(std::min)(1.0,double(numerator)/denominator));
                    double error=errorZero-2*alpha*numerator+alpha*alpha*denominator;
                    if(error*8<errorHalfFour)opacity=static_cast<float>(alpha);
                }
            }
            for(unsigned c=0;c<3;++c)row.rgba[src*4+c]=pal[src*4+c]/255.f;row.rgba[src*4+3]=opacity;
        }
        if(r.blendPalettes.size()>=16)r.blendPalettes.pop_front();r.blendPalettes.push_back(std::move(row));found=--r.blendPalettes.end();
    }
    r.blendPalettes.splice(r.blendPalettes.end(),r.blendPalettes,found);
    return *found;
}
GLuint SpriteBlendPalette(Renderer& r,const HardwareFrameBridge::Unit& u)
{
    const auto& found=FittedSpritePalette(r,u);
    if(!r.blendPalette)glGenTextures(1,&r.blendPalette);r.api.ActiveTexture(TEX0+1);glBindTexture(GL_TEXTURE_2D,r.blendPalette);
    if(!r.haveBlendPalette || r.blendUploaded!=found.rgba)
    {
        Parameters();glTexImage2D(GL_TEXTURE_2D,0,0x8814,256,1,0,GL_RGBA,GL_FLOAT,found.rgba.data());r.blendUploaded=found.rgba;r.haveBlendPalette=true;
    }
    return r.blendPalette;
}
