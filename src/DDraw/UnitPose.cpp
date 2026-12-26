#include "config.h"
#if HARDWARE_RENDERER_ENABLE
#include "UnitPose.h"
// Pose arithmetic adapted from Code-Herder, copyright 2026, MIT.
// Full notice: GpuModels.LICENSE.txt.
#include <algorithm>
#include <cmath>
#include <limits>

namespace UnitPose
{
    namespace
    {
        void Rotate(float c,float s,float& a,float& b)
        {float next=a*c-b*s;b=a*s+b*c;a=next;}
        uint16_t Turn(uint16_t a,uint16_t b,int weight)
        {
            int d=static_cast<uint16_t>(b-a);if(d>32768)d-=65536;
            // 64 bits also covers the exactly antipodal +32768 case.
            return static_cast<uint16_t>(a+((static_cast<int64_t>(d)*weight)>>16));
        }
        uint16_t PieceTurn(uint16_t a,uint16_t b,int weight)
        {
            int d=static_cast<uint16_t>(b-a);if(d>32768)d-=65536;
            // Instant COB `turn ... now;` resets (e.g. 3/4/6/8-fold symmetric
            // spinners wrapping 120°/90°/60°/45° back to 0° in one tick) jump
            // far past continuous rotation speed. Snap to `b` instead of
            // whipping backward across the reset.
            if(d>=6554 || d<= -6554)return b;
            return static_cast<uint16_t>(a+((static_cast<int64_t>(d)*weight)>>16));
        }
    }
    Matrix Local(const std::array<uint16_t,3>& t,const Vec3& d)
    {
        constexpr float k=6.283185307179586f/65536.f;
        float c[3],s[3];for(int i=0;i<3;++i)if(t[i]){c[i]=cosf(t[i]*k);s[i]=sinf(t[i]*k);}
        Matrix m={};
        for(int i=0;i<3;++i)
        {
            float x=i==0?1.f:0.f,y=i==1?1.f:0.f,z=i==2?1.f:0.f;
            if(t[2])Rotate(c[2],s[2],x,y);
            if(t[0])Rotate(c[0],s[0],y,z);
            if(t[1])Rotate(c[1],s[1],x,z);
            m[i]=x;m[4+i]=y;m[8+i]=z;
        }
        m[3]=d.x;m[7]=d.y;m[11]=d.z;return m;
    }
    Matrix Multiply(const Matrix& a,const Matrix& b)
    {
        Matrix m={};for(int r=0;r<3;++r)
        {
            for(int c=0;c<3;++c)m[r*4+c]=a[r*4]*b[c]+a[r*4+1]*b[4+c]+a[r*4+2]*b[8+c];
            m[r*4+3]=a[r*4]*b[3]+a[r*4+1]*b[7]+a[r*4+2]*b[11]+a[r*4+3];
        }
        return m;
    }
    Vec3 Transform(const Matrix& m,const Vec3& v)
    {return {m[0]*v.x+m[1]*v.y+m[2]*v.z+m[3],m[4]*v.x+m[5]*v.y+m[6]*v.z+m[7],m[8]*v.x+m[9]*v.y+m[10]*v.z+m[11]};}
    namespace
    {
        // Each edge is visited once, including reverse-numbered hierarchies.
        // Output is parent-first; a grey node is a cycle, not a drawable pose.
        bool Ordered(const Skeleton& s,unsigned* order)
        {
            const size_t count=s.joints.size();if(!count || count>MaxPieces || s.base>=count)return false;
            uint8_t state[MaxPieces]={};unsigned chain[MaxPieces],written=0;
            for(unsigned start=0;start<count;++start)
            {
                int joint=start;unsigned depth=0;
                while(joint>=0)
                {
                    if(static_cast<size_t>(joint)>=count || state[joint]==1)return false;
                    if(state[joint]==2)break;
                    state[joint]=1;chain[depth++]=static_cast<unsigned>(joint);joint=s.joints[joint].parent;
                }
                while(depth){unsigned index=chain[--depth];state[index]=2;order[written++]=index;}
            }
            return written==count;
        }
    }
    bool Validate(const Skeleton& s){unsigned order[MaxPieces];return Ordered(s,order);}
    bool Compose(const Skeleton& s,const Sample& cur,const Sample* prev,int64_t now,
                 int64_t frequency,bool interpolate,Result& result)
    {
        unsigned order[MaxPieces];if(cur.pieces.size()!=s.joints.size() || !Ordered(s,order))return false;
        int weight=-1;
        if(interpolate && prev && frequency>0 && prev->pieces.size()==cur.pieces.size() &&
            prev->identity==cur.identity && prev->model==cur.model && prev->epoch==cur.epoch &&
            static_cast<uint32_t>(cur.tick-prev->tick)>0 && static_cast<uint32_t>(cur.tick-prev->tick)<=8 &&
            prev->tickStart>0 && cur.tickStart>prev->tickStart && now>=cur.tickStart)
        {
            const double span=static_cast<double>(cur.tickStart-prev->tickStart);
            const double elapsed=static_cast<double>(now-cur.tickStart),ms=span*1000.0/frequency;
            if(ms>.5 && ms<500 && elapsed<span)weight=static_cast<int>(elapsed*65536.0/span);
        }
        Result next;next.matrices.resize(s.joints.size());next.flags.resize(s.joints.size());
        next.interpolated=weight>=0;
        Matrix accumulated[MaxPieces];
        for(size_t nextPiece=0;nextPiece<s.joints.size();++nextPiece)
            {
                size_t i=order[nextPiece];int parent=s.joints[i].parent;
                auto turns=cur.pieces[i].turn;float coordinate[3]={};
                const bool interpPiece=weight>=0 && (prev->pieces[i].flags&1);
                for(unsigned axis=0;axis<3;++axis)
                {
                    int64_t move=cur.pieces[i].move[axis];
                    if(interpPiece)
                    {
                        int64_t a=prev->pieces[i].move[axis],delta=move-a;
                        move=a+((delta*weight)>>16);
                        turns[axis]=PieceTurn(prev->pieces[i].turn[axis],turns[axis],weight);
                    }
                    coordinate[axis]=static_cast<float>(static_cast<int64_t>(s.joints[i].offset[axis])+move)/65536.f;
                    if(i==s.base)
                    {
                        uint16_t body=weight>=0?Turn(prev->body[axis],cur.body[axis],weight):cur.body[axis];
                        turns[axis]=static_cast<uint16_t>(turns[axis]+body);
                    }
                }
                Matrix local=Local(turns,{coordinate[0],coordinate[1],coordinate[2]});
                accumulated[i]=parent<0 ? local : Multiply(accumulated[parent],local);
                next.flags[i]=cur.pieces[i].flags; // discrete visibility always CURRENT
                if(next.flags[i]&1)next.matrices[i]=accumulated[i];
                else next.matrices[i].fill(0); // hidden parent still poses its children
            }
        result=std::move(next);return true;
    }
}

#endif // HARDWARE_RENDERER_ENABLE
