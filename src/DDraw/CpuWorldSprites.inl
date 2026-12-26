// Synchronous CPU-only world blits. Source snapshots and cached remaps never
// borrow engine pixels beyond this call, and never add GPU work.
struct CpuSpriteProfile
{
    unsigned keyed=0,remapped=0,raw=0,sourceMiss=0,sourceRejected=0,overlapRejected=0,simpleRleKept=0,rawDraws=0,rleDraws=0,remapDraws=0,overwriteOnly=0;
    uint64_t pixels=0;double checkMs=0,drawMs=0;size_t cacheBytes=0;
};
CpuSpriteProfile g_cpuSpriteProfile;
struct CpuMappedSprite {std::weak_ptr<const Sprite> source;const Sprite* identity=nullptr;std::array<BYTE,256> row;std::vector<BYTE> pixels;size_t charge=0;};
std::list<CpuMappedSprite> g_cpuMapped;
std::unordered_multimap<const Sprite*,std::list<CpuMappedSprite>::iterator> g_cpuMappedIndex;
size_t g_cpuMapBytes=0,g_cpuMapBuildRemaining=256*1024,g_cpuSourceBuildRemaining=1024*1024;
std::vector<BYTE> g_cpuRawScratch;
void EraseCpuMapped(std::list<CpuMappedSprite>::iterator old)
{
    auto range=g_cpuMappedIndex.equal_range(old->identity);for(auto at=range.first;at!=range.second;++at)if(at->second==old){g_cpuMappedIndex.erase(at);break;}
    g_cpuMapBytes-=old->charge;g_cpuMapped.erase(old);
}
const BYTE* CpuMappedPixels(const std::shared_ptr<const Sprite>& sprite,const std::array<BYTE,256>& row)
{
    auto range=g_cpuMappedIndex.equal_range(sprite.get());unsigned variants=0;
    for(auto at=range.first;at!=range.second;++at)
    {
        ++variants;auto entry=at->second;
        if(entry->source.lock()==sprite && entry->row==row){g_cpuMapped.splice(g_cpuMapped.end(),g_cpuMapped,entry);return entry->pixels.data();}
    }
    size_t area=sprite->pixels.size(),charge=area+sizeof(CpuMappedSprite)+128;
    if(area>g_cpuMapBuildRemaining || charge>8*1024*1024)return nullptr;
    try
    {
        CpuMappedSprite made;made.source=sprite;made.identity=sprite.get();made.row=row;made.charge=charge;made.pixels.resize(area);
        for(size_t n=0;n<area;++n)made.pixels[n]=row[sprite->pixels[n]];
        if(variants>=8){for(auto at=g_cpuMapped.begin();at!=g_cpuMapped.end();++at)if(at->identity==sprite.get()){EraseCpuMapped(at);break;}}
        while(!g_cpuMapped.empty() && (g_cpuMapped.size()>=256 || g_cpuMapBytes+charge>8*1024*1024))EraseCpuMapped(g_cpuMapped.begin());
        g_cpuMapped.push_back(std::move(made));auto at=g_cpuMapped.end();--at;
        try{g_cpuMappedIndex.emplace(sprite.get(),at);}catch(...){g_cpuMapped.erase(at);return nullptr;}
        g_cpuMapBytes+=charge;g_cpuMapBuildRemaining-=area;return at->pixels.data();
    }catch(...){return nullptr;}
}
bool SnapshotCpuRows(const BYTE* source,unsigned stride,const RECT& crop,BYTE* out)
{
    __try{for(LONG y=crop.top;y<crop.bottom;++y){memcpy(out,source+static_cast<size_t>(y)*stride+crop.left,crop.right-crop.left);out+=crop.right-crop.left;}return true;}
    __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
__declspec(noinline) void CpuKeyedCopySimd(const BYTE* source,const BYTE* output,unsigned width,BYTE key,BYTE* destination,int pitch,const RECT& crop)
{
    const __m128i keyed=_mm_set1_epi8(static_cast<char>(key));
    for(LONG y=crop.top;y<crop.bottom;++y)
    {
        const BYTE* original=source+static_cast<size_t>(y)*width+crop.left;const BYTE* values=output+static_cast<size_t>(y)*width+crop.left;BYTE* out=destination;unsigned x=0,count=crop.right-crop.left;
        for(;x+16<=count;x+=16)
        {
            __m128i input=_mm_loadu_si128(reinterpret_cast<const __m128i*>(original+x)),mask=_mm_cmpeq_epi8(input,keyed);unsigned transparent=_mm_movemask_epi8(mask);
            if(transparent==65535)continue;
            __m128i value=source==output?input:_mm_loadu_si128(reinterpret_cast<const __m128i*>(values+x));
            if(transparent)value=_mm_or_si128(_mm_and_si128(mask,_mm_loadu_si128(reinterpret_cast<const __m128i*>(out+x))),_mm_andnot_si128(mask,value));
            _mm_storeu_si128(reinterpret_cast<__m128i*>(out+x),value);
        }
        for(;x<count;++x)if(original[x]!=key)out[x]=values[x];destination+=pitch;
    }
}

void CpuKeyedCopy(const BYTE* source,const BYTE* output,unsigned width,BYTE key,BYTE* destination,int pitch,const RECT& crop)
{
    if(CaptureSIMD()){CpuKeyedCopySimd(source,output,width,key,destination,pitch,crop);return;}
    for(LONG y=crop.top;y<crop.bottom;++y){size_t at=static_cast<size_t>(y)*width+crop.left;for(LONG x=0;x<crop.right-crop.left;++x)if(source[at+x]!=key)destination[x]=output[at+x];destination+=pitch;}
}
