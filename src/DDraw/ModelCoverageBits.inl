// Conservative world ownership, one bit per pixel. Engine-thread edits only.
class WorldCoverageBits
{
    unsigned width=0,height=0,pitch=0;
    std::vector<DWORD> words;
public:
    void Reset(unsigned w,unsigned h){width=w;height=h;pitch=(w+31)/32;words.assign(static_cast<size_t>(pitch)*h,0);}
    void Clear(){std::fill(words.begin(),words.end(),DWORD(0));}
    size_t Bytes()const{return words.size()*sizeof(DWORD);}
    const DWORD* Data()const{return words.empty()?nullptr:words.data();}
    unsigned Pitch()const{return pitch;}
    void Set(const RECT& r,bool owned)
    {
        if(r.left<0 || r.top<0 || r.right>static_cast<LONG>(width) || r.bottom>static_cast<LONG>(height) || r.left>=r.right || r.top>=r.bottom)return;
        unsigned first=r.left/32,last=(r.right-1)/32;
        DWORD left=~DWORD(0)<<(r.left&31),right=~DWORD(0)>>(31-((r.right-1)&31));
        for(LONG y=r.top;y<r.bottom;++y)
        {
            DWORD* row=words.data()+static_cast<size_t>(y)*pitch;
            if(first==last){DWORD mask=left&right;if(owned)row[first]|=mask;else row[first]&=~mask;}
            else
            {
                if(owned){row[first]|=left;row[last]|=right;}else{row[first]&=~left;row[last]&=~right;}
                if(last>first+1)std::fill(row+first+1,row+last,owned?~DWORD(0):DWORD(0));
            }
        }
    }
    bool Any(LONG leftEdge,LONG top,LONG rightEdge,LONG bottom)const
    {
        // Invalid queries cannot certify empty ownership.
        if(leftEdge<0 || top<0 || rightEdge>static_cast<LONG>(width) || bottom>static_cast<LONG>(height))return true;
        if(leftEdge>=rightEdge || top>=bottom)return false;
        unsigned first=leftEdge/32,last=(rightEdge-1)/32;
        DWORD left=~DWORD(0)<<(leftEdge&31),right=~DWORD(0)>>(31-((rightEdge-1)&31));
        for(LONG y=top;y<bottom;++y)
        {
            const DWORD* row=words.data()+static_cast<size_t>(y)*pitch;
            if(first==last){if(row[first]&(left&right))return true;}
            else {if((row[first]&left) || (row[last]&right))return true;for(unsigned x=first+1;x<last;++x)if(row[x])return true;}
        }
        return false;
    }
    bool Any(const RECT& r)const{return Any(r.left,r.top,r.right,r.bottom);}
};
