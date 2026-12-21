// One bounded owned indexed baseline; no scene/mesh ownership is retained.
// Scrolling/effect-heavy frames fall back to the original single full upload.
void UploadBasePalette(Renderer& r,const DWORD* palette)
{
    r.api.ActiveTexture(TEX0+1);glBindTexture(GL_TEXTURE_2D,r.palette);
    bool upload=!r.havePalettePixels || memcmp(r.palettePixels.data(),palette,1024);
#ifdef TADR_MODEL_TEST
    upload=upload || g_testFullBaseUpload;
#endif
    if(upload)
    {
        Parameters();glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,256,1,0,GL_RGBA,GL_UNSIGNED_BYTE,palette);
        memcpy(r.palettePixels.data(),palette,1024);r.havePalettePixels=true;
    }
}
void UploadBaseIndices(Renderer& r,const WorldFrame& frame,bool& changed)
{
    r.api.ActiveTexture(TEX0);glBindTexture(GL_TEXTURE_2D,r.worldIndices);changed=false;
    const size_t area=frame.indices.size(),limit=16*1024*1024;
    auto full=[&](){glPixelStorei(GL_UNPACK_ROW_LENGTH,0);glTexSubImage2D(GL_TEXTURE_2D,0,0,0,frame.width,frame.height,GL_LUMINANCE,GL_UNSIGNED_BYTE,frame.indices.data());r.baseUploadBytes+=area;++r.baseUploadCalls;r.baseFullUpload=true;changed=true;};
    bool cache=!r.baseCacheDisabled && area<=limit;
#ifdef TADR_MODEL_TEST
    cache=cache && !g_testFullBaseUpload;
#endif
    if(!cache){r.baseIndexValid=false;full();return;}
    if(r.baseWidth!=frame.width || r.baseHeight!=frame.height)r.baseRetryFrames=0;
    if(r.baseRetryFrames){--r.baseRetryFrames;r.baseIndexValid=false;full();return;}
    try
    {
        if(!r.baseIndexValid || r.baseWidth!=frame.width || r.baseHeight!=frame.height || r.baseIndices.size()!=area)
        {
#ifdef TADR_MODEL_TEST
            if(g_testBaseAllocationFailure)throw std::bad_alloc();
#endif
            if(r.baseIndices.capacity()<area){std::vector<BYTE> exact(area);r.baseIndices.swap(exact);}else r.baseIndices.resize(area);
            if(r.baseIndices.capacity()>limit){std::vector<BYTE>().swap(r.baseIndices);r.baseCacheDisabled=true;full();return;}
            full();memcpy(r.baseIndices.data(),frame.indices.data(),area);r.baseWidth=frame.width;r.baseHeight=frame.height;r.baseIndexValid=true;return;
        }
        RECT rectangles[8];unsigned count=0;size_t bytes=0;bool whole=false;
        for(unsigned band=0;band<frame.height && !whole;band+=32)
        {
            unsigned top=frame.height,bottom=0,left=frame.width,right=0;
            for(unsigned y=band;y<(std::min)(band+32,frame.height);++y)
            {
                const BYTE* a=frame.indices.data()+size_t(y)*frame.width;const BYTE* b=r.baseIndices.data()+size_t(y)*frame.width;r.baseCheckBytes+=frame.width;
                if(!memcmp(a,b,frame.width))continue;
                unsigned l=0,rr=frame.width;
                while(rr-l>=64 && !memcmp(a+l,b+l,64))l+=64;while(l<rr && a[l]==b[l])++l;
                while(rr-l>=64 && !memcmp(a+rr-64,b+rr-64,64))rr-=64;while(rr>l && a[rr-1]==b[rr-1])--rr;
                left=(std::min)(left,l);right=(std::max)(right,rr);top=(std::min)(top,y);bottom=y+1;
            }
            if(top==frame.height)continue;
            bytes+=size_t(right-left)*(bottom-top);
            if(count==8 || bytes>=area/2){whole=true;break;}
            rectangles[count++]={static_cast<LONG>(left),static_cast<LONG>(top),static_cast<LONG>(right),static_cast<LONG>(bottom)};
        }
        // Dense updates avoid maintaining a redundant CPU copy; periodically retry
        // so stationary/sparse scenes regain reuse without waiting for a resize.
        if(whole){r.baseRetryFrames=8;r.baseIndexValid=false;full();return;}
        if(!count)return;
        r.baseRectCount=count;for(unsigned n=0;n<count;++n)r.baseRects[n]=rectangles[n];
        glPixelStorei(GL_UNPACK_ROW_LENGTH,frame.width);
        for(unsigned n=0;n<count;++n)
        {
            const RECT& d=rectangles[n];unsigned w=d.right-d.left,h=d.bottom-d.top;const BYTE* source=frame.indices.data()+size_t(d.top)*frame.width+d.left;
            glTexSubImage2D(GL_TEXTURE_2D,0,d.left,d.top,w,h,GL_LUMINANCE,GL_UNSIGNED_BYTE,source);r.baseUploadBytes+=size_t(w)*h;++r.baseUploadCalls;
            for(unsigned y=0;y<h;++y)memcpy(r.baseIndices.data()+size_t(d.top+y)*frame.width+d.left,source+size_t(y)*frame.width,w);
        }
        glPixelStorei(GL_UNPACK_ROW_LENGTH,0);changed=true;
    }
    catch(...){r.baseIndexValid=false;r.baseCacheDisabled=true;std::vector<BYTE>().swap(r.baseIndices);full();}
}
