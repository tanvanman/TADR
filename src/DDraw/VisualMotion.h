#pragma once
#include "UnitPose.h"
#include <algorithm>
#include <cmath>
#include <list>
#include <unordered_map>

// Owned presentation history only. Never follows engine addresses or writes
// simulation positions. Movement spans use the same observed clock as bone posing.
namespace VisualMotion
{
    struct Track
    {
        float x=0,y=0,shadowY=0,dx=0,dy=0,shadowDy=0;
        int64_t start=0,span=0;bool interpolate=false,shadowInterpolate=false;
        int anchorX=0,anchorY=0,shadowAnchorY=0,orderZ=0,orderHeight=0;uint32_t orderId=0;
        bool displayGrid=false,aircraft=false;
        bool Empty()const{return x==0 && y==0 && shadowY==0 && (!interpolate || (dx==0 && dy==0)) && (!shadowInterpolate || (dx==0 && shadowDy==0));}
        int PadX()const{return static_cast<int>(ceilf(fabsf(x)+(interpolate?fabsf(dx):0)))+1;}
        int PadY()const{return static_cast<int>(ceilf((std::max)(fabsf(y)+(interpolate?fabsf(dy):0),fabsf(shadowY)+(shadowInterpolate?fabsf(shadowDy):0))))+1;}
    };
    inline UnitPose::Vec3 Offset(const Track& t,int64_t now,int64_t frequency,bool shadow=false)
    {
        if(shadow && !t.shadowInterpolate && t.interpolate)return {0,0,0};
        UnitPose::Vec3 result={t.x,shadow?t.shadowY:t.y,0};
        if(!(shadow?t.shadowInterpolate:t.interpolate) || frequency<=0 || t.span<=0 || now<t.start || now-t.start>=t.span)return result;
        double ms=static_cast<double>(t.span)*1000.0/frequency;if(ms<=.5 || ms>=500)return result;
        float remaining=static_cast<float>(1.0-static_cast<double>(now-t.start)/t.span);
        result.x-=t.dx*remaining;result.y-=(shadow?t.shadowDy:t.dy)*remaining;return result;
    }
    inline UnitPose::Vec3 OnDisplayGrid(const Track& t,UnitPose::Vec3 value,float scaleX,float scaleY,bool shadow=false,int copyX=0,int copyY=0)
    {
        // A whole display-pixel translation preserves a tile's sample phase.
        // At144Hz the motion still advances at display-pixel resolution, without
        // adding a bilinear blur to crisp texels at each fractional position.
        // Leave zero-offset axes untouched so stationary anchors never shift at
        // non-integer display scales when a track is present.
        if(!t.displayGrid || !std::isfinite(scaleX) || !std::isfinite(scaleY) || scaleX<.5f || scaleY<.5f || scaleX>16 || scaleY>16)return value;
        int x=t.anchorX+copyX,y=(shadow?t.shadowAnchorY:t.anchorY)+copyY;
        if(value.x!=0.f)value.x=static_cast<float>(floor((x+static_cast<double>(value.x))*scaleX+.5)/scaleX-x);
        if(value.y!=0.f)value.y=static_cast<float>(floor((y+static_cast<double>(value.y))*scaleY+.5)/scaleY-y);
        return value;
    }
    class History
    {
        struct Snapshot {std::array<int32_t,3> world={},camera={};uint32_t tick=0;int64_t clock=0;int ground=0;bool groundValid=false;};
        struct Entry {uint64_t model=0,epoch=0;Snapshot current,previous;bool hasCurrent=false,hasPrevious=false,following=false;uint32_t seenTick=0;std::list<uint64_t>::iterator age;};
    public:
        struct Statistics {uint64_t observations=0,changes=0,repeats=0,gaps=0,cameraBypasses=0;};
    private:
        Statistics statistics;
        uint32_t observedTick=0,previousObservedTick=0;bool hasObservedTick=false,hasPreviousObservedTick=false;
        std::unordered_map<uint64_t,Entry> entries;std::list<uint64_t> age;
    public:
        void Clear(){entries.clear();age.clear();statistics=Statistics();hasObservedTick=hasPreviousObservedTick=false;}
        void ObserveTick(uint32_t tick)
        {
            if(!hasObservedTick){observedTick=tick;hasObservedTick=true;hasPreviousObservedTick=false;}
            else if(tick!=observedTick){previousObservedTick=observedTick;hasPreviousObservedTick=true;observedTick=tick;}
        }
        Statistics Stats()const{return statistics;}
        size_t Size()const{return entries.size();}
        Track Capture(const UnitPose::Sample& pose,const std::array<int32_t,3>& world,const std::array<int32_t,3>& camera,bool groundValid=false,int ground=0,bool aircraft=false,bool cameraFollowing=false)
        {
            ObserveTick(pose.tick);++statistics.observations;
            auto found=entries.find(pose.identity);
            if(found==entries.end())
            {
                if(entries.size()>=4096){entries.erase(age.front());age.pop_front();}
                age.push_back(pose.identity);Entry entry;entry.model=pose.model;entry.epoch=pose.epoch;entry.age=--age.end();
                try{found=entries.emplace(pose.identity,std::move(entry)).first;}catch(...){age.pop_back();throw;}
            }
            auto& e=found->second;age.splice(age.end(),age,e.age);
            Snapshot next;next.world=world;next.camera=camera;next.tick=pose.tick;next.clock=pose.tickStart;next.ground=ground;next.groundValid=groundValid;
            bool identityChanged=!e.hasCurrent || e.model!=pose.model || e.epoch!=pose.epoch;
            uint32_t tickDistance=static_cast<uint32_t>(next.tick-e.seenTick);
            // One observed world update may contain several simulation ticks.
            // A visibility gap means missing an OBSERVED update, not merely a
            // tick-number increment larger than one. Large jumps still snap.
            bool gap=e.hasCurrent && tickDistance && (tickDistance>8 || !hasPreviousObservedTick || e.seenTick!=previousObservedTick);
            bool viewChanged=e.hasCurrent && e.following!=cameraFollowing;
            if(identityChanged || gap || viewChanged)
            {
                if(gap)++statistics.gaps;
                e.hasCurrent=true;e.hasPrevious=false;e.current=next;e.model=pose.model;e.epoch=pose.epoch;
            }
            else if(next.world!=e.current.world || next.ground!=e.current.ground || next.groundValid!=e.current.groundValid)
            {
                // Simulation ticks can outnumber movement updates. Keep the
                // last DISTINCT position timestamp across unchanged ticks.
                // Repeated captures inside one tick may refine its raw position,
                // but cannot introduce a zero-duration interpolation segment.
                ++statistics.changes;
                if(next.clock>e.current.clock){e.previous=e.current;e.hasPrevious=true;}
                e.current=next;
            }
            else
            {
                ++statistics.repeats;
                // Once a whole measured movement interval passed without a new
                // position, retire the pair. A later start must not blend across
                // a long idle period. Equality keeps a late same-tick update valid.
                if(!e.hasPrevious || (e.current.clock>e.previous.clock && next.clock-e.current.clock>e.current.clock-e.previous.clock))
                {e.hasPrevious=false;e.current=next;}
            }
            e.seenTick=next.tick;e.following=cameraFollowing;
            Track t;
            // Stock anchors truncate relative X/Z and floor half of whole Y.
            // Keep subpixel remainders on both axes whenever the unit is
            // actively moving so slope height steps and selection outlines stay
            // continuous, and zero them when at rest so stationary units and
            // odd-height structures match stock integer anchors.
            uint32_t relativeX=static_cast<uint32_t>(world[0])-static_cast<uint32_t>(camera[0]),relativeZ=static_cast<uint32_t>(world[2])-static_cast<uint32_t>(camera[2]);
            float fracX=(relativeX&65535)/65536.f,z=(relativeZ&65535)/65536.f;
            int height=static_cast<int16_t>(static_cast<uint32_t>(world[1])>>16);
            t.anchorX=static_cast<int16_t>(relativeX>>16)+128;t.anchorY=static_cast<int16_t>(relativeZ>>16)-(height>>1)+32;
            t.shadowAnchorY=groundValid?static_cast<int16_t>(relativeZ>>16)-(ground>>1)+32:t.anchorY;
            t.orderZ=static_cast<int16_t>(static_cast<uint32_t>(world[2])>>16);t.orderHeight=height;t.orderId=static_cast<uint32_t>(pose.identity>>32);t.aircraft=aircraft;t.displayGrid=true;
            bool cameraStable=!cameraFollowing && camera[0]==e.current.camera[0] && camera[2]==e.current.camera[2] &&
                (!e.hasPrevious || (camera[0]==e.previous.camera[0] && camera[2]==e.previous.camera[2]));
            if(!cameraStable)++statistics.cameraBypasses;
            if(e.hasPrevious && cameraStable)
            {
                int64_t d[3];bool bounded=true;for(unsigned i=0;i<3;++i){d[i]=static_cast<int64_t>(world[i])-e.previous.world[i];bounded=bounded && d[i]>=-64ll*65536 && d[i]<=64ll*65536;}
                t.start=e.current.clock;t.span=e.current.clock-e.previous.clock;
                if(!bounded)e.hasPrevious=false; // a teleport must not revive on a repeated sample
                if(bounded && t.span>0)
                {
                    t.dx=static_cast<float>(d[0]/65536.0);t.dy=static_cast<float>((d[2]-.5*d[1])/65536.0);
                    t.interpolate=(d[0]!=0 || d[1]!=0 || d[2]!=0);
                    if(t.interpolate)
                    {
                        t.x=fracX;
                        t.y=z-(static_cast<float>(world[1]/131072.0)-(height>>1));
                    }
                    int64_t groundDelta=static_cast<int64_t>(ground)-e.previous.ground;
                    if(groundValid && e.previous.groundValid && groundDelta>=-128 && groundDelta<=128)
                    {
                        t.shadowDy=static_cast<float>(d[2]/65536.0-.5*groundDelta);
                        t.shadowInterpolate=(d[0]!=0 || d[2]!=0 || groundDelta!=0);
                        if(t.shadowInterpolate)
                        {
                            t.shadowY=z-static_cast<float>(ground*.5-(ground>>1));
                        }
                    }
                }
            }
            return t;
        }
    };
}
