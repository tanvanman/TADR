// Owned indexed-image helpers. Exact byte comparisons remain authoritative;
// the hash is only an accelerator, never proof of matching source content.
bool FastCaptureBytes()
{
#ifdef TADR_MODEL_TEST
    return !g_testR23Mode;
#else
    return true;
#endif
}
bool CaptureSIMD()
{
    static const bool available=IsProcessorFeaturePresent(PF_XMMI64_INSTRUCTIONS_AVAILABLE)!=0;
#ifdef TADR_MODEL_TEST
    return available && !g_testNoCaptureSIMD && FastCaptureBytes();
#else
    return available;
#endif
}
__declspec(noinline) size_t SimdCoverageCount(const std::vector<BYTE>& bytes)
{
    size_t at=0;__m128i sums=_mm_setzero_si128(),ones=_mm_set1_epi8(1),full=_mm_set1_epi8(-1),zero=_mm_setzero_si128();
    for(;at+16<=bytes.size();at+=16)
    {
        __m128i values=_mm_loadu_si128(reinterpret_cast<const __m128i*>(bytes.data()+at));
        sums=_mm_add_epi64(sums,_mm_sad_epu8(_mm_and_si128(_mm_cmpeq_epi8(values,full),ones),zero));
    }
    unsigned long long lanes[2];_mm_storeu_si128(reinterpret_cast<__m128i*>(lanes),sums);
    size_t count=static_cast<size_t>(lanes[0]+lanes[1]);for(;at<bytes.size();++at)count+=bytes[at]==255;return count;
}
size_t OwnedCoverageCount(const std::vector<BYTE>& bytes)
{
    return CaptureSIMD()?SimdCoverageCount(bytes):static_cast<size_t>(std::count(bytes.begin(),bytes.end(),BYTE(255)));
}
unsigned long long SpriteContentHash(const std::vector<BYTE>& bytes)
{
    #ifdef TADR_MODEL_TEST
    if(g_testSpriteHashCollision)return 7;
#endif
    unsigned long long hash=14695981039346656037ull;size_t at=0;
    if(FastCaptureBytes())for(;at+4<=bytes.size();at+=4)
    {DWORD word;memcpy(&word,bytes.data()+at,4);hash^=word;hash*=1099511628211ull;}
    for(;at<bytes.size();++at){hash^=bytes[at];hash*=1099511628211ull;}return hash;
}
__declspec(noinline) void SimdSpriteExtents(Sprite& sprite)
{
    RECT extent={static_cast<LONG>(sprite.width),static_cast<LONG>(sprite.height),0,0},lightExtent=extent;
    const bool simd=true;__m128i key=_mm_set1_epi8(static_cast<char>(sprite.key)),dark=_mm_set1_epi8(79);
    for(unsigned y=0;y<sprite.height;++y)
    {
        unsigned x=0;const BYTE* row=sprite.pixels.data()+static_cast<size_t>(y)*sprite.width;
        auto include=[&](RECT& r,unsigned first,unsigned last)
        {r.left=(std::min)(r.left,static_cast<LONG>(first));r.right=(std::max)(r.right,static_cast<LONG>(last+1));r.top=(std::min)(r.top,static_cast<LONG>(y));r.bottom=static_cast<LONG>(y+1);};
        if(simd)for(;x+16<=sprite.width;x+=16)
        {
            __m128i values=_mm_loadu_si128(reinterpret_cast<const __m128i*>(row+x));unsigned visible=static_cast<unsigned>(~_mm_movemask_epi8(_mm_cmpeq_epi8(values,key)))&65535u;
            unsigned lit=visible & static_cast<unsigned>(~_mm_movemask_epi8(_mm_cmpeq_epi8(values,dark)));
            unsigned long first,last;if(visible){_BitScanForward(&first,visible);_BitScanReverse(&last,visible);include(extent,x+first,x+last);}
            if(lit){_BitScanForward(&first,lit);_BitScanReverse(&last,lit);include(lightExtent,x+first,x+last);}
        }
        for(;x<sprite.width;++x)if(row[x]!=sprite.key){include(extent,x,x);if(row[x]!=79)include(lightExtent,x,x);}
    }
    auto pad=[&](RECT r){if(r.left>=r.right || r.top>=r.bottom)return RECT{};return RECT{(std::max)(0L,r.left-1),(std::max)(0L,r.top-1),(std::min)(static_cast<LONG>(sprite.width),r.right+1),(std::min)(static_cast<LONG>(sprite.height),r.bottom+1)};};
    sprite.visible=pad(extent);sprite.lightVisible=pad(lightExtent);
}
void SpriteExtents(Sprite& sprite)
{
    if(CaptureSIMD()){SimdSpriteExtents(sprite);return;}
    RECT extent={static_cast<LONG>(sprite.width),static_cast<LONG>(sprite.height),0,0},lightExtent=extent;
    for(unsigned y=0;y<sprite.height;++y)for(unsigned x=0;x<sprite.width;++x)if(sprite.pixels[static_cast<size_t>(y)*sprite.width+x]!=sprite.key)
    {
        extent.left=(std::min)(extent.left,static_cast<LONG>(x));extent.right=(std::max)(extent.right,static_cast<LONG>(x+1));extent.top=(std::min)(extent.top,static_cast<LONG>(y));extent.bottom=(std::max)(extent.bottom,static_cast<LONG>(y+1));
        if(sprite.pixels[static_cast<size_t>(y)*sprite.width+x]!=79){lightExtent.left=(std::min)(lightExtent.left,static_cast<LONG>(x));lightExtent.right=(std::max)(lightExtent.right,static_cast<LONG>(x+1));lightExtent.top=(std::min)(lightExtent.top,static_cast<LONG>(y));lightExtent.bottom=(std::max)(lightExtent.bottom,static_cast<LONG>(y+1));}
    }
    auto pad=[&](RECT r){if(r.left>=r.right || r.top>=r.bottom)return RECT{};return RECT{(std::max)(0L,r.left-1),(std::max)(0L,r.top-1),(std::min)(static_cast<LONG>(sprite.width),r.right+1),(std::min)(static_cast<LONG>(sprite.height),r.bottom+1)};};
    sprite.visible=pad(extent);sprite.lightVisible=pad(lightExtent);
}

__declspec(noinline) unsigned SimdOwnership(const BYTE* data,size_t count)
{
    size_t at=0;unsigned flags=0;__m128i zero=_mm_setzero_si128();
    for(;at+16<=count;at+=16)
    {
        __m128i values=_mm_loadu_si128(reinterpret_cast<const __m128i*>(data+at));
        if(_mm_movemask_epi8(_mm_cmpeq_epi8(values,zero)))flags|=1;
        if(_mm_movemask_epi8(values))flags|=2;
        if(flags==3)return flags;
    }
    for(;at<count;++at){if(data[at]==0)flags|=1;if(data[at]>=128)flags|=2;if(flags==3)break;}return flags;
}
unsigned ClassifyOwnership(const BYTE* data,size_t count)
{
    if(CaptureSIMD())return SimdOwnership(data,count);
    unsigned flags=0;for(size_t n=0;n<count;++n){if(data[n]==0)flags|=1;if(data[n]>=128)flags|=2;if(flags==3)break;}return flags;
}
bool MaskHasZero(const std::vector<BYTE>& mask)
{
#ifdef TADR_MODEL_TEST
    if(g_testR24Mode)return std::find(mask.begin(),mask.end(),BYTE(0))!=mask.end();
#endif
    return !mask.empty() && memchr(mask.data(),0,mask.size())!=nullptr;
}
