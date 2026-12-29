// Immutable frames retain rectangular ownership without allocating pixel masks.
// Engine-thread edits materialise privately. Rare const legacy uploads cache a
// separate immutable expansion with atomic publication for concurrent readers.
class OwnershipMask
{
    std::vector<BYTE> bytes;
    std::vector<uint64_t> bits;bool packed=false;
    unsigned width=0,height=0;RECT rectangle={};bool compact=false;
    mutable std::shared_ptr<const std::vector<BYTE>> expansion;
    const std::vector<BYTE>& Dense()const
    {
        if(!compact && !packed)return bytes;
        auto copy=std::atomic_load(&expansion);
        if(!copy)
        {
            auto made=std::make_shared<std::vector<BYTE>>(size(),BYTE(0));
            if(packed)for(unsigned y=0;y<height;++y)CopyRow(made->data()+static_cast<size_t>(y)*width,y,0,width,width);
            else for(LONG y=rectangle.top;y<rectangle.bottom;++y)memset(made->data()+static_cast<size_t>(y)*width+rectangle.left,255,rectangle.right-rectangle.left);
            std::shared_ptr<const std::vector<BYTE>> candidate=made;
            std::atomic_compare_exchange_strong(&expansion,&copy,candidate);copy=std::atomic_load(&expansion);
        }
        return *copy;
    }
    std::vector<BYTE>& Write(){if(compact || packed){bytes=Dense();compact=packed=false;bits.clear();expansion.reset();}return bytes;}
    static uint64_t Low(unsigned n){return n>=64?~uint64_t(0):(uint64_t(1)<<n)-1;}
    unsigned Words()const{return (width+63)/64;}
    void ChangeBits(RECT crop,bool value)
    {
        for(LONG y=crop.top;y<crop.bottom;++y)for(unsigned word=crop.left/64;word<=static_cast<unsigned>((crop.right-1)/64);++word)
        {
            unsigned left=(std::max)(crop.left,static_cast<LONG>(word*64))-word*64,right=(std::min)(crop.right,static_cast<LONG>((word+1)*64))-word*64;
            auto& target=bits[static_cast<size_t>(y)*Words()+word];uint64_t mask=Low(right)&~Low(left);if(value)target|=mask;else target&=~mask;
        }
    }
    void PackRectangle(){bits.assign(static_cast<size_t>(Words())*height,0);if(rectangle.left<rectangle.right && rectangle.top<rectangle.bottom)ChangeBits(rectangle,true);compact=false;packed=true;expansion.reset();}
public:
    OwnershipMask()=default;
    OwnershipMask(const OwnershipMask& v):bytes(v.bytes),bits(v.bits),packed(v.packed),width(v.width),height(v.height),rectangle(v.rectangle),compact(v.compact),expansion(std::atomic_load(&v.expansion)){}
    OwnershipMask(OwnershipMask&&)=default;
    OwnershipMask& operator=(const OwnershipMask& v){if(this!=&v){bytes=v.bytes;bits=v.bits;packed=v.packed;width=v.width;height=v.height;rectangle=v.rectangle;compact=v.compact;expansion=std::atomic_load(&v.expansion);}return *this;}
    OwnershipMask& operator=(OwnershipMask&&)=default;
    OwnershipMask& operator=(std::vector<BYTE> v){clear();bytes=std::move(v);return *this;}
    operator const std::vector<BYTE>&()const{return Dense();}
    bool operator==(const OwnershipMask& v)const{return Dense()==v.Dense();}
    bool operator==(const std::vector<BYTE>& v)const{return Dense()==v;}
    size_t size()const{return compact || packed?static_cast<size_t>(width)*height:bytes.size();}
    bool empty()const{return size()==0;}
    size_t capacity()const{auto cached=std::atomic_load(&expansion);return bytes.capacity()+bits.capacity()*8+(cached?cached->capacity():0);}
    void clear(){bytes.clear();bits.clear();expansion.reset();width=height=0;rectangle={};compact=packed=false;}
    void assign(size_t count,BYTE value){clear();bytes.assign(count,value);}
    void resize(size_t count){Write().resize(count);}
    void swap(OwnershipMask& v){bytes.swap(v.bytes);bits.swap(v.bits);std::swap(packed,v.packed);std::swap(width,v.width);std::swap(height,v.height);std::swap(rectangle,v.rectangle);std::swap(compact,v.compact);expansion.swap(v.expansion);}
    BYTE* data(){return Write().data();}const BYTE* data()const{return Dense().data();}
    std::vector<BYTE>::iterator begin(){return Write().begin();}std::vector<BYTE>::iterator end(){return Write().end();}
    std::vector<BYTE>::const_iterator begin()const{return Dense().begin();}std::vector<BYTE>::const_iterator end()const{return Dense().end();}
    BYTE& operator[](size_t n){return Write()[n];}
    BYTE operator[](size_t n)const{return packed?((bits[n/width*Words()+(n%width)/64]>>((n%width)%64))&1?255:0):compact?(n%width>=static_cast<size_t>(rectangle.left) && n%width<static_cast<size_t>(rectangle.right) && n/width>=static_cast<size_t>(rectangle.top) && n/width<static_cast<size_t>(rectangle.bottom)?255:0):bytes[n];}
    bool Compact()const{return compact;}
    const RECT& Bounds()const{return rectangle;} // meaningful only when Compact()
    void SetRect(unsigned w,unsigned h,RECT r)
    {
        clear();width=w;height=h;compact=true;RECT bounds={0,0,static_cast<LONG>(w),static_cast<LONG>(h)};
        if(!IntersectRect(&rectangle,&r,&bounds))rectangle={};
    }
    bool TryCompact(unsigned w,unsigned h)
    {
        if(compact)return true;if(packed)Write();if(bytes.size()!=static_cast<size_t>(w)*h)return false;
        RECT box={static_cast<LONG>(w),static_cast<LONG>(h),0,0};
        for(unsigned y=0;y<h;++y)for(unsigned x=0;x<w;++x){BYTE v=bytes[static_cast<size_t>(y)*w+x];if(v!=0 && v!=255)return false;if(v){box.left=(std::min)(box.left,static_cast<LONG>(x));box.top=(std::min)(box.top,static_cast<LONG>(y));box.right=(std::max)(box.right,static_cast<LONG>(x+1));box.bottom=(std::max)(box.bottom,static_cast<LONG>(y+1));}}
        if(box.right==0)box={};
        for(unsigned y=0;y<h;++y)for(unsigned x=0;x<w;++x)if(bytes[static_cast<size_t>(y)*w+x]!=(x>=static_cast<unsigned>(box.left) && x<static_cast<unsigned>(box.right) && y>=static_cast<unsigned>(box.top) && y<static_cast<unsigned>(box.bottom)?255:0))return false;
        SetRect(w,h,box);return true;
    }
    size_t Coverage()const
    {
        if(compact)return static_cast<size_t>(rectangle.right-rectangle.left)*(rectangle.bottom-rectangle.top);
        if(!packed)return OwnedCoverageCount(bytes);size_t count=0;
        for(uint64_t v:bits){v-=v>>1&0x5555555555555555ull;v=(v&0x3333333333333333ull)+(v>>2&0x3333333333333333ull);v=(v+(v>>4))&0x0f0f0f0f0f0f0f0full;count+=(v*0x0101010101010101ull)>>56;}return count;
    }
    bool HasZero()const{return compact || packed?Coverage()!=size():MaskHasZero(bytes);}
    unsigned Classify(RECT crop,unsigned stride)const
    {
        if(packed)
        {
            unsigned flags=0;
            for(LONG y=crop.top;y<crop.bottom && flags!=3;++y)for(unsigned word=crop.left/64;word<=static_cast<unsigned>((crop.right-1)/64);++word)
            {
                unsigned left=(std::max)(crop.left,static_cast<LONG>(word*64))-word*64,right=(std::min)(crop.right,static_cast<LONG>((word+1)*64))-word*64;
                uint64_t mask=Low(right)&~Low(left),value=bits[static_cast<size_t>(y)*Words()+word]&mask;if(value)flags|=2;if(value!=mask)flags|=1;
            }return flags;
        }
        if(compact)
        {
            RECT hit={};if(!IntersectRect(&hit,&crop,&rectangle))return 1;
            return EqualRect(&hit,&crop)?2:3;
        }
        unsigned flags=0;
        if(crop.left==0 && crop.right==static_cast<LONG>(stride))return ClassifyOwnership(bytes.data()+static_cast<size_t>(crop.top)*stride,static_cast<size_t>(crop.bottom-crop.top)*stride);
        for(LONG y=crop.top;y<crop.bottom && flags!=3;++y)flags|=ClassifyOwnership(bytes.data()+static_cast<size_t>(y)*stride+crop.left,crop.right-crop.left);return flags;
    }
    size_t ResidentBytes()const{auto cached=std::atomic_load(&expansion);return bytes.size()+bits.size()*8+(cached?cached->size():0);}
    bool Packed()const{return packed;}
    bool Any(RECT crop,unsigned stride)const
    {
        if(packed)
        {
            if(crop.left>=crop.right || crop.top>=crop.bottom)return false;
            for(LONG y=crop.top;y<crop.bottom;++y)for(unsigned word=crop.left/64;word<=static_cast<unsigned>((crop.right-1)/64);++word)
            {
                unsigned left=(std::max)(crop.left,static_cast<LONG>(word*64))-word*64,right=(std::min)(crop.right,static_cast<LONG>((word+1)*64))-word*64;
                if(bits[static_cast<size_t>(y)*Words()+word]&(Low(right)&~Low(left)))return true;
            }return false;
        }
        if(compact){RECT hit={};return IntersectRect(&hit,&crop,&rectangle)!=0;}
        for(LONG y=crop.top;y<crop.bottom;++y){const BYTE* row=bytes.data()+static_cast<size_t>(y)*stride+crop.left;if(std::any_of(row,row+crop.right-crop.left,[](BYTE value){return value!=0;}))return true;}return false;
    }
    void CopyRow(BYTE* out,unsigned y,unsigned x,unsigned count,unsigned stride)const
    {
        if(packed)
        {
            static const auto expanded=[](){std::array<std::array<BYTE,8>,256> table={};for(unsigned v=0;v<256;++v)for(unsigned bit=0;bit<8;++bit)table[v][bit]=(v>>bit)&1?255:0;return table;}();
            BYTE encoded[256];unsigned done=0;
            while(done<count){unsigned chunk=(std::min)(2048u,count-done);CopyPackedRow(encoded,y,x+done,chunk,stride);for(unsigned n=0;n<chunk;n+=8)memcpy(out+done+n,expanded[encoded[n/8]].data(),(std::min)(8u,chunk-n));done+=chunk;}return;
        }
        if(!compact){memcpy(out,bytes.data()+static_cast<size_t>(y)*stride+x,count);return;}
        memset(out,0,count);if(y<static_cast<unsigned>(rectangle.top) || y>=static_cast<unsigned>(rectangle.bottom))return;
        unsigned left=(std::max)(x,static_cast<unsigned>(rectangle.left)),right=(std::min)(x+count,static_cast<unsigned>(rectangle.right));if(left<right)memset(out+left-x,255,right-left);
    }
    void CopyPackedRow(BYTE* out,unsigned y,unsigned x,unsigned count,unsigned stride)const
    {
        unsigned length=(count+7)/8;
        if(packed)
        {
            for(unsigned n=0;n<length;++n){unsigned at=x+n*8,word=at/64,shift=at%64;uint64_t value=bits[static_cast<size_t>(y)*Words()+word]>>shift;if(shift>56 && word+1<Words())value|=bits[static_cast<size_t>(y)*Words()+word+1]<<(64-shift);out[n]=static_cast<BYTE>(value);}
            if(count%8)out[length-1]&=static_cast<BYTE>((1u<<(count%8))-1);return;
        }
        memset(out,0,length);
        if(compact)
        {
            if(y<static_cast<unsigned>(rectangle.top) || y>=static_cast<unsigned>(rectangle.bottom))return;
            unsigned left=(std::max)(x,static_cast<unsigned>(rectangle.left)),right=(std::min)(x+count,static_cast<unsigned>(rectangle.right));
            if(left>=right)return;left-=x;right-=x;unsigned first=left/8,last=(right-1)/8;
            if(first==last){out[first]=static_cast<BYTE>(((1u<<(right-left))-1)<<(left%8));return;}
            out[first]=static_cast<BYTE>(255u<<(left%8));if(last>first+1)memset(out+first+1,255,last-first-1);out[last]=static_cast<BYTE>((1u<<(right-last*8))-1);return;
        }
        const BYTE* source=bytes.data()+static_cast<size_t>(y)*stride+x;unsigned n=0;
        for(;n+16<=count;n+=16){unsigned mask=_mm_movemask_epi8(_mm_loadu_si128(reinterpret_cast<const __m128i*>(source+n)));out[n/8]=static_cast<BYTE>(mask);out[n/8+1]=static_cast<BYTE>(mask>>8);}
        for(;n<count;++n)if(source[n]>=128)out[n/8]|=static_cast<BYTE>(1u<<(n%8));
    }
    void Erase(RECT crop,unsigned stride)
    {
        if(crop.left>=crop.right || crop.top>=crop.bottom)return;
        if(packed){ChangeBits(crop,false);if(expansion)expansion.reset();return;}
        if(compact)
        {
            RECT hit={};if(!IntersectRect(&hit,&rectangle,&crop))return;
            if(EqualRect(&hit,&rectangle))rectangle={};
            else if(hit.left==rectangle.left && hit.right==rectangle.right && hit.top==rectangle.top)rectangle.top=hit.bottom;
            else if(hit.left==rectangle.left && hit.right==rectangle.right && hit.bottom==rectangle.bottom)rectangle.bottom=hit.top;
            else if(hit.top==rectangle.top && hit.bottom==rectangle.bottom && hit.left==rectangle.left)rectangle.left=hit.right;
            else if(hit.top==rectangle.top && hit.bottom==rectangle.bottom && hit.right==rectangle.right)rectangle.right=hit.left;
            else {if(PackedMasks()){PackRectangle();ChangeBits(crop,false);}else{auto& out=Write();for(LONG y=crop.top;y<crop.bottom;++y)memset(out.data()+static_cast<size_t>(y)*stride+crop.left,0,crop.right-crop.left);}return;}
            if(expansion)expansion.reset();return;
        }
        for(LONG y=crop.top;y<crop.bottom;++y)memset(bytes.data()+static_cast<size_t>(y)*stride+crop.left,0,crop.right-crop.left);
    }
    bool LoadPacked(unsigned w,unsigned h,const std::vector<BYTE>& source)
    {
        if(!w || !h || source.size()!=static_cast<size_t>((w+7)/8)*h)return false;
        if(w%8)for(unsigned y=0;y<h;++y)if(source[static_cast<size_t>(y)*((w+7)/8)+(w+7)/8-1]&~((1u<<(w%8))-1))return false;
        clear();width=w;height=h;packed=true;bits.assign(static_cast<size_t>(Words())*height,0);
        for(unsigned y=0;y<h;++y)memcpy(bits.data()+static_cast<size_t>(y)*Words(),source.data()+static_cast<size_t>(y)*((w+7)/8),(w+7)/8);return true;
    }
    void Clip(RECT crop,unsigned stride)
    {
        if(packed)
        {
            Erase(RECT{0,0,static_cast<LONG>(width),crop.top},stride);Erase(RECT{0,crop.bottom,static_cast<LONG>(width),static_cast<LONG>(height)},stride);
            Erase(RECT{0,crop.top,crop.left,crop.bottom},stride);Erase(RECT{crop.right,crop.top,static_cast<LONG>(width),crop.bottom},stride);return;
        }
        if(compact){RECT clipped={};if(IntersectRect(&clipped,&rectangle,&crop))rectangle=clipped;else rectangle={};if(expansion)expansion.reset();return;}
        for(unsigned y=0;y<bytes.size()/stride;++y)
        {
            BYTE* row=bytes.data()+static_cast<size_t>(y)*stride;
            if(y<static_cast<unsigned>(crop.top) || y>=static_cast<unsigned>(crop.bottom)){memset(row,0,stride);continue;}
            memset(row,0,crop.left);memset(row+crop.right,0,stride-crop.right);
        }
    }
};
size_t OwnedCoverageCount(const OwnershipMask& mask){return mask.Coverage();}
bool MaskHasZero(const OwnershipMask& mask){return mask.HasZero();}
