// Copy recovered coverage by row spans, without per-pixel packed-mask division.
// Refuse aliased translations: their original interleaved write order matters.
bool CopyRecoveryRows(const Layer& layer,const RECT& visible,const std::vector<BYTE>& pixels,
    const std::vector<BYTE>* coverage,BYTE key,bool light)
{
    if(!layer.unit || !g_tracking.pixels || !g_tracking.canvasWidth || !g_tracking.canvasHeight || g_tracking.pitch<static_cast<int>(g_tracking.canvasWidth))return false;
    const auto& u=*layer.unit;size_t area=static_cast<size_t>(u.width)*u.height;
    if(!u.width || pixels.size()!=area || (coverage && coverage->size()!=area) || layer.mask.size()!=area)return false;
    int tx=g_tracking.copied?g_tracking.copyX:0,ty=g_tracking.copied?g_tracking.copyY:0;
    if(visible.left<tx || visible.top<ty || visible.right>tx+static_cast<LONG>(g_tracking.canvasWidth) || visible.bottom>ty+static_cast<LONG>(g_tracking.canvasHeight))return false;
    RECT local=visible;OffsetRect(&local,-layer.rect.left,-layer.rect.top);
    if(local.left<0 || local.top<0 || local.right>static_cast<LONG>(u.width) || local.bottom>static_cast<LONG>(u.height))return false;
    const BYTE* blend=nullptr;
    if(u.blend && (light || u.opacity<1))
    {
        if(u.blend->size()<(light?8192u:65536u))return false;
        blend=u.blend->data();
    }
    const unsigned blendOffset=light?79u:0u;
    const __m128i zero=_mm_setzero_si128();
    const __m128i transparent=_mm_set1_epi8(static_cast<char>(coverage?0:key));
    if(g_tracking.copied)
    {
        if(!g_tracking.display || g_tracking.displayPitch<static_cast<int>(g_tracking.displayWidth))return false;
        uint64_t a=reinterpret_cast<uintptr_t>(g_tracking.pixels),b=reinterpret_cast<uintptr_t>(g_tracking.display);
        uint64_t spanA=uint64_t(g_tracking.pitch)*g_tracking.canvasHeight,spanB=uint64_t(g_tracking.displayPitch)*g_tracking.displayHeight,limit=~uintptr_t(0);
        if(spanA>limit-a || spanB>limit-b)return false;uint64_t ae=a+spanA,be=b+spanB;
        if(a<be && b<ae && !(a==b && g_tracking.pitch==g_tracking.displayPitch && tx==0 && ty==0))return false;
    }
    BYTE owned[256];
    for(LONG row=local.top;row<local.bottom;++row)
    {
#ifdef TADR_MODEL_TEST
        g_testRecoveryVisits+=local.right-local.left;
#endif
        LONG pendingLeft=-1,pendingRight=0;
        auto flush=[&]()
        {
            if(pendingLeft<0)return;LONG x=layer.rect.left+pendingLeft,y=layer.rect.top+row;
            const BYTE* source=pixels.data()+static_cast<size_t>(row)*u.width+pendingLeft;
            BYTE* destination=const_cast<BYTE*>(static_cast<const BYTE*>(g_tracking.pixels))+static_cast<size_t>(y-ty)*g_tracking.pitch+x-tx;size_t length=pendingRight-pendingLeft;
            if(blend)for(size_t n=0;n<length;++n)destination[n]=blend[(static_cast<unsigned>(source[n])-blendOffset)*256+destination[n]];
            else memcpy(destination,source,length);
            if(g_tracking.copied && y>=0 && y<static_cast<LONG>(g_tracking.displayHeight))
            {
                LONG left=(std::max)(x,LONG(0)),right=(std::min)(x+static_cast<LONG>(length),static_cast<LONG>(g_tracking.displayWidth));
                if(left<right){BYTE* display=const_cast<BYTE*>(static_cast<const BYTE*>(g_tracking.display))+static_cast<size_t>(y)*g_tracking.displayPitch+left;if(display!=destination+left-x)memcpy(display,destination+left-x,right-left);}
            }
            pendingLeft=-1;
        };
        auto span=[&](LONG left,LONG right){if(pendingLeft>=0 && pendingRight==left)pendingRight=right;else{flush();pendingLeft=left;pendingRight=right;}};
        for(LONG col=local.left;col<local.right;col+=256)
        {
            unsigned count=(std::min)(LONG(256),local.right-col);layer.mask.CopyRow(owned,row,col,count,u.width);
            size_t start=static_cast<size_t>(row)*u.width+col;
            const BYTE* software=coverage?coverage->data()+start:pixels.data()+start;
            BYTE transparentByte=coverage?0:key;
            for(unsigned at=0;at<count;at+=16)
            {
                unsigned length=(std::min)(16u,count-at),bits=0;
                if(length==16)
                {
                    __m128i excluded=_mm_cmpeq_epi8(_mm_loadu_si128(reinterpret_cast<const __m128i*>(owned+at)),zero);
                    __m128i transparentPixels=_mm_cmpeq_epi8(_mm_loadu_si128(reinterpret_cast<const __m128i*>(software+at)),transparent);
                    bits=static_cast<unsigned>(~_mm_movemask_epi8(_mm_or_si128(excluded,transparentPixels)))&65535;
                }
                else for(unsigned n=0;n<length;++n)if(owned[at+n] && software[at+n]!=transparentByte)bits|=1u<<n;
                while(bits){unsigned long first=0;_BitScanForward(&first,bits);unsigned last=first+1;while(last<length && (bits&(1u<<last)))++last;span(col+at+first,col+at+last);bits&=~(((1u<<(last-first))-1u)<<first);}
            }
        }
        flush();
    }
    return true;
}

bool CopyRecoveredSpans(const Layer& layer,const RECT& visible)
{
#ifdef TADR_MODEL_TEST
    if(!g_testRecovery46Copies)return false;
#endif
    return CopyRecoveryRows(layer,visible,layer.softwarePixels,&layer.softwareMask,0,false);
}
