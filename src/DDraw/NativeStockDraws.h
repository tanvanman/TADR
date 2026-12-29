#pragma once
#include "config.h"
#include "HardwareFrameBridge.h"
#include "StockPolygonBounds.h"
#ifndef TADR_MODEL_TEST
#include "tamem.h"
#include "tafunctions.h"
#endif
#include <algorithm>
#include <cstdint>
#include <climits>

// Retail draw-command ABI, verified against the pinned EXE and raw exports.
// No raster is replaced here. Conservative bounds exclude stock writes from
// the owned native layer, including stores that leave the same colour behind.
namespace NativeStockDraws
{
    enum Kind { Image, Rect, Line, Circle, Copy, Tile, Font, Context, Particles, Polygon, TexturedQuad, SolidRect, KindCount };
    struct Target { int width,height,pitch;const BYTE* pixels;DWORD reserved[3];RECT clip;DWORD flags; };
    #pragma pack(push,1)
    struct Gaf { WORD width,height;SHORT hotX,hotY;BYTE key,compressed;WORD subimages;DWORD reserved;const BYTE* color;const BYTE* depth; };
    #pragma pack(pop)
    inline bool ParticleSpan(uintptr_t first,uintptr_t last,uintptr_t capacity)
    {
        // These are pointer-vector byte offsets, not particle counts. A busy
        // battle can legitimately exceed the former 16384-byte (4096 item) cap.
        return first<=last && last<=capacity && (!capacity || first) &&
            !(first%4) && !(last%4) && !(capacity%4) && capacity-first<=65536u*4;
    }
    inline void Write(const Target& t,const RECT& r,bool conservative=false)
    {
        RECT clipped={},clip={t.clip.left,t.clip.top,t.clip.right+1,t.clip.bottom+1};
        if(IntersectRect(&clipped,&clip,&r))
        {if(conservative)HardwareFrameBridge::ObserveConservativeWrite(t.pixels,t.pitch,clipped);else HardwareFrameBridge::ObserveWrite(t.pixels,t.pitch,clipped);}
    }
    inline bool Coordinate(DWORD value){int v=static_cast<int>(value);return v>=-16384 && v<=16384;}
    inline void Observe(Kind kind,const DWORD* args)
    {
        if(!HardwareFrameBridge::HasCandidate())return;
        __try
        {
            if(kind==Font)
            {
                const BYTE* pixels=reinterpret_cast<const BYTE*>(args[1]);int pitch=args[2];
                if(!HardwareFrameBridge::TracksPixels(pixels,pitch))return;
                const BYTE* font=reinterpret_cast<const BYTE*>(args[3]);
                const BYTE* text=reinterpret_cast<const BYTE*>(args[4]);
                int width=0;unsigned n=0;
                for(;n<1024 && text[n] && text[n]!=10;++n)
                    if(text[n]>=font[3])
                    {
                        WORD offset=*reinterpret_cast<const WORD*>(font+4+(text[n]-font[3])*2);
                        if(offset)width+=font[offset];
                    }
                if(n==1024 || width>16384){HardwareFrameBridge::RejectCandidate("unbounded-font-write");return;}
                if(!Coordinate(args[5]) || !Coordinate(args[6])){HardwareFrameBridge::RejectCandidate("unbounded-font-position");return;}
                int x=static_cast<int>(args[5]),y=static_cast<int>(args[6])-static_cast<signed char>(font[2]);
                RECT bounds={x,y,x+width,y+font[0]};HardwareFrameBridge::ObserveWrite(pixels,pitch,bounds);return;
            }
            if(!args[1])
            {
                // A null target selects the currently locked engine context.
                // Its allocation cannot be inferred safely here.
                HardwareFrameBridge::RejectCandidate("implicit-stock-target");return;
            }
            Target t=*reinterpret_cast<const Target*>(args[1]);
            if(!HardwareFrameBridge::TracksPixels(t.pixels,t.pitch))return;
            if(t.width<1 || t.height<1 || t.width>8192 || t.height>8192 || t.pitch<t.width ||
                t.clip.left<-32768 || t.clip.top<-32768 || t.clip.right>32767 || t.clip.bottom>32767)
            {HardwareFrameBridge::RejectCandidate("invalid-stock-target");return;}
            RECT bounds={t.clip.left,t.clip.top,t.clip.right+1,t.clip.bottom+1};
            if((kind==Image || kind==Copy) && (!Coordinate(args[3]) || !Coordinate(args[4])) ||
                (kind==Line && (!Coordinate(args[2]) || !Coordinate(args[3]) || !Coordinate(args[4]) || !Coordinate(args[5]))) ||
                ((kind==Circle || kind==Tile) && (!Coordinate(args[2]) || !Coordinate(args[3]))))
            {HardwareFrameBridge::RejectCandidate("unbounded-stock-position");return;}
            switch(kind)
            {
            case Image:
                {
                    Gaf image=*reinterpret_cast<const Gaf*>(args[2]);
                    // Retail B7F90/B8500 recurse through these same observed
                    // entry points for each child. Only the low byte is count;
                    // the high byte selects a child blit class. Observe leaves,
                    // not the parent's entire clip (which erases every layer).
                    if(image.subimages&255)return;
                    if(image.width<=8192 && image.height<=8192)
                    {
                        int x=static_cast<int>(args[3])-image.hotX,y=static_cast<int>(args[4])-image.hotY;
                        if(HardwareFrameBridge::MayOverlap(t.pixels,t.pitch,x,y,x+image.width,y+image.height))
                            HardwareFrameBridge::NoteStockGaf(args[0],0,image.width,image.height,image.compressed!=0);
                        // Remap/dither/effect GAFs still skip their transparent
                        // source pixels. A bounding rectangle needlessly turns
                        // the whole underlying unit back into a stock sprite.
                        HardwareFrameBridge::ObserveImageWrite(t.pixels,t.pitch,t.clip,x,y,image.width,image.height,image.color,image.key,image.compressed!=0,true);
                        return;
                    }
                    break;
                }
            case Rect:
            case SolidRect:
                if(args[2]){bounds=*reinterpret_cast<const RECT*>(args[2]);if(bounds.left<-16384 || bounds.top<-16384 || bounds.right>16384 || bounds.bottom>16384){HardwareFrameBridge::RejectCandidate("unbounded-stock-rect");return;}++bounds.right;++bounds.bottom;}
                break;
            case Line:
                bounds={(std::min)(static_cast<int>(args[2]),static_cast<int>(args[4])),
                    (std::min)(static_cast<int>(args[3]),static_cast<int>(args[5])),
                    (std::max)(static_cast<int>(args[2]),static_cast<int>(args[4]))+1,
                    (std::max)(static_cast<int>(args[3]),static_cast<int>(args[5]))+1};break;
            case Circle:
                {
                    int x=args[2],y=args[3],radius=args[4];
                    if(radius<0 || radius>16384){HardwareFrameBridge::RejectCandidate("unbounded-circle");return;}
                    bounds={x-radius,y-radius,x+radius+1,y+radius+1};break;
                }
            case Copy:
                {
                    Target source=*reinterpret_cast<const Target*>(args[2]);
                    if(source.width<0 || source.height<0 || source.width>8192 || source.height>8192)
                    {HardwareFrameBridge::RejectCandidate("unbounded-stock-copy");return;}
                    int x=args[3],y=args[4];bounds={x,y,x+source.width,y+source.height};break;
                }
            case Tile:
                bounds={static_cast<LONG>(args[2]),static_cast<LONG>(args[3]),static_cast<LONG>(args[2])+32,static_cast<LONG>(args[3])+32};break;
            case Polygon:
            case TexturedQuad:
                {
                    // Retail 004C0310 forwards (target, XY, count, colour)
                    // to 004C0330; 004C7580 takes (target, GAF, four XY, UV).
                    // Effect/debris wrappers project first, then use these
                    // writers exclusively. Mask the projected hull, not their
                    // full target clip. One pixel pads span rounding.
                    int count=kind==Polygon ? static_cast<int>(args[3]) : 4;
                    const LONG* points=reinterpret_cast<const LONG*>(args[kind==Polygon ? 2 : 3]);
                    if(kind==TexturedQuad && (!args[2] || !points))return;
                    if(!count)return;
                    if(count<0 || count>4096 || !points){HardwareFrameBridge::RejectCandidate("unbounded-stock-polygon");return;}
                    PolygonFootprint footprint;RECT clip={t.clip.left,t.clip.top,t.clip.right+1,t.clip.bottom+1};
                    int status=PolygonBounds(points,count,clip,footprint);auto& profile=PolygonStatistics();
                    profile.wide+=footprint.wide;profile.offscreen+=footprint.wide && status==0;profile.conservative+=status>0 && footprint.arithmeticRisk;
                    if(status<0){HardwareFrameBridge::RejectCandidate("unbounded-stock-polygon");return;}
                    if(!status)return;bounds=footprint.rect;
                    break;
                }
            case Particles:
                {
                    int layer=static_cast<SHORT>(args[2]);
                    if(layer<0 || layer>=10){HardwareFrameBridge::RejectCandidate("unknown-particle-layer");return;}
#ifndef TADR_MODEL_TEST
                    const TAdynmemStruct* main=*TAmainStruct_PtrPtr;
                    if(!main || !main->ParticleLayers){HardwareFrameBridge::RejectCandidate("invalid-particle-bank");return;}
                    const ParticleLayerStruct& bank=main->ParticleLayers[layer];
                    void* const* first=bank.begin;
                    void* const* last=bank.end;
                    void* const* capacity=bank.capacity;
#else
                    const BYTE* main=*reinterpret_cast<const BYTE* const*>(0x00511DE8);
                    const BYTE* bank=*reinterpret_cast<const BYTE* const*>(main+0x38D77)+layer*16;
                    const DWORD* first=*reinterpret_cast<const DWORD* const*>(bank+4);
                    const DWORD* last=*reinterpret_cast<const DWORD* const*>(bank+8);
                    const DWORD* capacity=*reinterpret_cast<const DWORD* const*>(bank+12);
#endif
                    if(!ParticleSpan(reinterpret_cast<uintptr_t>(first),reinterpret_cast<uintptr_t>(last),reinterpret_cast<uintptr_t>(capacity)))
                    {HardwareFrameBridge::RejectCandidate("invalid-particle-bank");return;}
                    for(;first!=last;++first)
                    {
                        DWORD table=*reinterpret_cast<const DWORD*>(*first);
                        if(table!=0x004FD638 && table!=0x004FD618 && table!=0x004FD5D8 && table!=0x004FD588 &&
                            table!=0x004FD5F8 && table!=0x004FD5B8 && table!=0x004FD5A8)
                        {HardwareFrameBridge::NoteWholeClip("unknown-particle-family",table);Write(t,bounds);return;}
                    }
                    return; // Known families write through observed image/bar primitives.
                }
            default:HardwareFrameBridge::NoteWholeClip("unknown-compound-writer",kind);break;
            }
            // 0x4CBBE0 (Copy / BlitSurface) is a 100% opaque clipped memcpy with
            // no color key and no destination read, matching SolidRect and Tile.
            Write(t,bounds,kind!=SolidRect && kind!=Tile && kind!=Copy);
        }
        __except(EXCEPTION_EXECUTE_HANDLER){HardwareFrameBridge::RejectCandidate("unreadable-stock-command");}
    }
    inline bool Relevant(Kind kind,const DWORD* args)
    {
        // Volatile scalar reads keep this rejection path free of SSE copies.
        // Invalid/unreadable commands go through the guarded observer instead.
        __try
        {
            if(kind==Font)return HardwareFrameBridge::TracksPixels(reinterpret_cast<const void*>(args[1]),args[2]);
            if(!args[1])return true;
            const volatile Target* target=reinterpret_cast<const volatile Target*>(args[1]);
            const void* pixels=target->pixels;int pitch=target->pitch;
            if(!HardwareFrameBridge::TracksPixels(pixels,pitch))return false;
            if((kind==Rect || kind==SolidRect) && args[2])
            {
                const volatile RECT* r=reinterpret_cast<const volatile RECT*>(args[2]);
                if(r->right==LONG_MAX || r->bottom==LONG_MAX)return true;
                return HardwareFrameBridge::MayOverlap(pixels,pitch,r->left,r->top,r->right+1,r->bottom+1);
            }
            if(kind==Tile && Coordinate(args[2]) && Coordinate(args[3]))
                return HardwareFrameBridge::MayOverlap(pixels,pitch,args[2],args[3],static_cast<int>(args[2])+32,static_cast<int>(args[3])+32);
            return true;
        }
        __except(EXCEPTION_EXECUTE_HANDLER){return true;}
    }
    inline void PreservedObserve(Kind kind,const DWORD* args)
    {
        if(!HardwareFrameBridge::HasCandidate())return;
        if(HardwareFrameBridge::OwnDirectPiece())return;
        if((kind==Rect || kind==SolidRect || kind==Tile) && HardwareFrameBridge::SkipStockRectangle(kind,args))return;
        if(kind==Font && HardwareFrameBridge::SkipStockFont(args))return;
        if((kind==Polygon || kind==TexturedQuad) && HardwareFrameBridge::SkipStockPolygon(kind,args))return;
        DWORD error=GetLastError();__declspec(align(16)) BYTE saved[512];
        __asm {lea eax,saved}
        __asm {fxsave [eax]}
        // Relevant can reach the spatial index and CRT routines. Preserve the
        // complete engine FP/SIMD state before that code, including rejects.
        __try {bool relevant=Relevant(kind,args);HardwareFrameBridge::CountStockCommand(kind,!relevant);if(relevant)Observe(kind,args);}
        __finally
        {
            __asm {lea eax,saved}
            __asm {fxrstor [eax]}
            SetLastError(error);
        }
    }

}
