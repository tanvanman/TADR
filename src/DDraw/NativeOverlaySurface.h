#pragma once
#include <ddraw.h>
#include "HardwareFrameBridge.h"
#include <cstdint>
// Borrowed adapter for synchronous TADR overlay draws. Overlay code must not
// retain this pointer. The engine and presenter continue to use the real surface.
class NativeOverlaySurface
#ifndef TADR_MODEL_TEST
    final
#endif
    : public IDirectDrawSurface
{
    LPDIRECTDRAWSURFACE surface;
    static bool SurfaceBytes(const DDSURFACEDESC& d,uintptr_t& begin,uintptr_t& end)
    {
        if(!d.lpSurface || !d.dwWidth || !d.dwHeight || d.dwWidth>8192 || d.dwHeight>8192 || d.lPitch<static_cast<LONG>(d.dwWidth) || d.lPitch>16384 || d.ddpfPixelFormat.dwRGBBitCount!=8)return false;
        begin=reinterpret_cast<uintptr_t>(d.lpSurface);size_t bytes=static_cast<size_t>(d.dwHeight-1)*d.lPitch+d.dwWidth;if(bytes>~uintptr_t(0)-begin)return false;end=begin+bytes;return true;
    }
    static bool Inside(const RECT& r,const DDSURFACEDESC& d)
    {return r.left>=0 && r.top>=0 && r.left<r.right && r.top<r.bottom && r.right<=static_cast<LONG>(d.dwWidth) && r.bottom<=static_cast<LONG>(d.dwHeight);}
    bool Opaque(LPRECT destination,LPDIRECTDRAWSURFACE source,LPRECT input,DWORD flags,RECT& bounds)
    {
        const DWORD allowed=DDBLT_WAIT|DDBLT_ASYNC|DDBLT_COLORFILL;if(flags&~allowed)return false;
        bool fill=(flags&DDBLT_COLORFILL)!=0;if(fill?(source!=nullptr):(source==nullptr))return false;
        DDSURFACEDESC target={};target.dwSize=sizeof(target);if(FAILED(surface->GetSurfaceDesc(&target)))return false;
        uintptr_t begin=0,end=0;if(!SurfaceBytes(target,begin,end))return false;
        if(!HardwareFrameBridge::CanOverwriteDisplay(target.lpSurface,target.dwWidth,target.dwHeight,target.lPitch))return false;
        bounds=destination?*destination:RECT{0,0,static_cast<LONG>(target.dwWidth),static_cast<LONG>(target.dwHeight)};if(!Inside(bounds,target))return false;
        LPDIRECTDRAWCLIPPER clipper=nullptr;HRESULT clipped=surface->GetClipper(&clipper);
        if(SUCCEEDED(clipped))
        {
            if(!clipper)return false;
            struct { RGNDATAHEADER hdr; RECT rc[4]; } rgn={};
            DWORD sz=sizeof(rgn);
            const HRESULT r=clipper->GetClipList(&bounds,reinterpret_cast<LPRGNDATA>(&rgn),&sz);
            clipper->Release();
            if(FAILED(r) || rgn.hdr.nCount!=1 || !EqualRect(&rgn.rc[0],&bounds))return false;
        }
        else if(clipped!=DDERR_NOCLIPPERATTACHED)return false;
        if(fill)return input==nullptr;
        DDSURFACEDESC from={};from.dwSize=sizeof(from);if(FAILED(source->GetSurfaceDesc(&from)))return false;
        uintptr_t first=0,last=0;if(!SurfaceBytes(from,first,last) || (begin<last && first<end))return false;
        RECT src=input?*input:RECT{0,0,static_cast<LONG>(from.dwWidth),static_cast<LONG>(from.dwHeight)};return Inside(src,from);
    }
    bool Keyed1To1(LPRECT destination,LPDIRECTDRAWSURFACE source,LPRECT input,DWORD flags,LPDDBLTFX fx,RECT& bounds,RECT& srcRect,BYTE& key)
    {
        if(!source)return false;
        const DWORD allowed=DDBLT_WAIT|DDBLT_ASYNC|DDBLT_KEYSRCOVERRIDE|DDBLT_KEYSRC;
        if((flags&~allowed) || !(flags&(DDBLT_KEYSRCOVERRIDE|DDBLT_KEYSRC)))return false;
        if(flags&DDBLT_KEYSRCOVERRIDE)
        {
            if(!fx || fx->ddckSrcColorkey.dwColorSpaceLowValue!=fx->ddckSrcColorkey.dwColorSpaceHighValue ||
                fx->ddckSrcColorkey.dwColorSpaceLowValue>255)return false;
            key=static_cast<BYTE>(fx->ddckSrcColorkey.dwColorSpaceLowValue);
        }
        else
        {
            DDCOLORKEY ck={};
            if(FAILED(source->GetColorKey(DDCKEY_SRCBLT,&ck)) || ck.dwColorSpaceLowValue!=ck.dwColorSpaceHighValue ||
                ck.dwColorSpaceLowValue>255)return false;
            key=static_cast<BYTE>(ck.dwColorSpaceLowValue);
        }
        DDSURFACEDESC target={};target.dwSize=sizeof(target);if(FAILED(surface->GetSurfaceDesc(&target)))return false;
        uintptr_t begin=0,end=0;if(!SurfaceBytes(target,begin,end))return false;
        if(!HardwareFrameBridge::CanOverwriteDisplay(target.lpSurface,target.dwWidth,target.dwHeight,target.lPitch))return false;
        bounds=destination?*destination:RECT{0,0,static_cast<LONG>(target.dwWidth),static_cast<LONG>(target.dwHeight)};if(!Inside(bounds,target))return false;
        LPDIRECTDRAWCLIPPER clipper=nullptr;HRESULT clipped=surface->GetClipper(&clipper);
        if(SUCCEEDED(clipped))
        {
            if(!clipper)return false;
            struct { RGNDATAHEADER hdr; RECT rc[4]; } rgn={};
            DWORD sz=sizeof(rgn);
            const HRESULT r=clipper->GetClipList(&bounds,reinterpret_cast<LPRGNDATA>(&rgn),&sz);
            clipper->Release();
            if(FAILED(r) || rgn.hdr.nCount!=1 || !EqualRect(&rgn.rc[0],&bounds))return false;
        }
        else if(clipped!=DDERR_NOCLIPPERATTACHED)return false;
        DDSURFACEDESC from={};from.dwSize=sizeof(from);if(FAILED(source->GetSurfaceDesc(&from)))return false;
        uintptr_t first=0,last=0;if(!SurfaceBytes(from,first,last) || (begin<last && first<end))return false;
        srcRect=input?*input:RECT{0,0,static_cast<LONG>(from.dwWidth),static_cast<LONG>(from.dwHeight)};
        if(!Inside(srcRect,from))return false;
        return (bounds.right-bounds.left)==(srcRect.right-srcRect.left) && (bounds.bottom-bounds.top)==(srcRect.bottom-srcRect.top);
    }
    void ObserveKeyedSource(LPDIRECTDRAWSURFACE source,const RECT& bounds,const RECT& srcRect,BYTE key)
    {
        DDSURFACEDESC sd={};sd.dwSize=sizeof(sd);
        const HRESULT locked=source->Lock(nullptr,&sd,DDLOCK_READONLY|DDLOCK_WAIT,nullptr);
        if(SUCCEEDED(locked) && sd.lpSurface && sd.lPitch>0 &&
            srcRect.left>=0 && srcRect.top>=0 && srcRect.right<=static_cast<LONG>(sd.dwWidth) && srcRect.bottom<=static_cast<LONG>(sd.dwHeight))
        {
            const BYTE* origin=static_cast<const BYTE*>(sd.lpSurface)+static_cast<size_t>(srcRect.top)*sd.lPitch+srcRect.left;
            HardwareFrameBridge::ObserveDisplayKeyedOverwrite(bounds,origin,sd.lPitch,key);
            source->Unlock(nullptr);
            return;
        }
        if(SUCCEEDED(locked))source->Unlock(nullptr);
        HardwareFrameBridge::ObserveDisplayWrite(&bounds);
    }
    void Fast(DWORD x,DWORD y,LPDIRECTDRAWSURFACE source,LPRECT rect)
    {
        if(!HardwareFrameBridge::HasCandidate())return;
        DDSURFACEDESC desc={};desc.dwSize=sizeof(desc);
        LONG w=0,h=0;
        if(rect){w=rect->right-rect->left;h=rect->bottom-rect->top;}
        else if(source && SUCCEEDED(source->GetSurfaceDesc(&desc))){w=desc.dwWidth;h=desc.dwHeight;}
        if(x>8192 || y>8192 || w<0 || h<0 || w>8192 || h>8192){HardwareFrameBridge::ObserveDisplayWrite(nullptr);return;}
        RECT bounds={static_cast<LONG>(x),static_cast<LONG>(y),static_cast<LONG>(x)+w,static_cast<LONG>(y)+h};
        HardwareFrameBridge::ObserveDisplayWrite(&bounds);
    }
public:
#ifdef TADR_MODEL_TEST
    bool OpaqueForTest(LPRECT a,LPDIRECTDRAWSURFACE b,LPRECT c,DWORD d){RECT bounds={};return Opaque(a,b,c,d,bounds);}
    static bool SurfaceBytesForTest(const DDSURFACEDESC& d){uintptr_t begin,end;return SurfaceBytes(d,begin,end);}
#endif
    explicit NativeOverlaySurface(LPDIRECTDRAWSURFACE value):surface(value){}
    HRESULT __stdcall QueryInterface(REFIID a,LPVOID* b) override {HardwareFrameBridge::RejectCandidate("overlay-interface-escape");return surface->QueryInterface(a,b);}
    ULONG __stdcall AddRef() override {return surface->AddRef();}
    ULONG __stdcall Release() override {return surface->Release();}
    HRESULT __stdcall AddAttachedSurface(LPDIRECTDRAWSURFACE a) override {return surface->AddAttachedSurface(a);}
    HRESULT __stdcall AddOverlayDirtyRect(LPRECT a) override {HardwareFrameBridge::ObserveDisplayWrite(a);return surface->AddOverlayDirtyRect(a);}
    HRESULT __stdcall Blt(LPRECT a,LPDIRECTDRAWSURFACE b,LPRECT c,DWORD d,LPDDBLTFX e) override
    {
        RECT bounds={},srcRect={};BYTE key=0;
        const bool hasCandidate=HardwareFrameBridge::HasCandidate();
        const bool opaque=hasCandidate && Opaque(a,b,c,d,bounds);
        const bool keyed=!opaque && hasCandidate && Keyed1To1(a,b,c,d,e,bounds,srcRect,key);
        if(!opaque && !keyed)HardwareFrameBridge::ObserveDisplayWrite(a);
        HRESULT result=surface->Blt(a,b,c,d,e);
        if(result==DD_OK)
        {
            if(opaque)HardwareFrameBridge::ObserveDisplayOverwrite(bounds);
            else if(keyed)ObserveKeyedSource(b,bounds,srcRect,key);
        }
        return result;
    }
    HRESULT __stdcall BltBatch(LPDDBLTBATCH a,DWORD b,DWORD c) override {HardwareFrameBridge::ObserveDisplayWrite(nullptr);return surface->BltBatch(a,b,c);}
    HRESULT __stdcall BltFast(DWORD a,DWORD b,LPDIRECTDRAWSURFACE c,LPRECT d,DWORD e) override
    {
        if(!HardwareFrameBridge::HasCandidate())return surface->BltFast(a,b,c,d,e);
        DDSURFACEDESC desc={};desc.dwSize=sizeof(desc);LONG w=0,h=0;
        if(d){w=d->right-d->left;h=d->bottom-d->top;}else if(c && SUCCEEDED(c->GetSurfaceDesc(&desc))){w=desc.dwWidth;h=desc.dwHeight;}
        if(a>8192 || b>8192 || w<0 || h<0 || w>8192 || h>8192){Fast(a,b,c,d);return surface->BltFast(a,b,c,d,e);}
        RECT rect={static_cast<LONG>(a),static_cast<LONG>(b),static_cast<LONG>(a)+w,static_cast<LONG>(b)+h},bounds={},srcRect={};
        BYTE key=0;
        const bool opaque=!(e&~DWORD(DDBLTFAST_WAIT)) && a<=8192 && b<=8192 && Opaque(&rect,c,d,0,bounds);
        const bool keyed=!opaque && !(e&~DWORD(DDBLTFAST_WAIT|DDBLTFAST_SRCCOLORKEY)) && (e&DDBLTFAST_SRCCOLORKEY)!=0 &&
            a<=8192 && b<=8192 && Keyed1To1(&rect,c,d,DDBLT_KEYSRC,nullptr,bounds,srcRect,key);
        if(!opaque && !keyed)Fast(a,b,c,d);
        HRESULT result=surface->BltFast(a,b,c,d,e);
        if(result==DD_OK)
        {
            if(opaque)HardwareFrameBridge::ObserveDisplayOverwrite(bounds);
            else if(keyed)ObserveKeyedSource(c,bounds,srcRect,key);
        }
        return result;
    }
    HRESULT __stdcall DeleteAttachedSurface(DWORD a,LPDIRECTDRAWSURFACE b) override {return surface->DeleteAttachedSurface(a,b);}
    HRESULT __stdcall EnumAttachedSurfaces(LPVOID a,LPDDENUMSURFACESCALLBACK b) override {return surface->EnumAttachedSurfaces(a,b);}
    HRESULT __stdcall EnumOverlayZOrders(DWORD a,LPVOID b,LPDDENUMSURFACESCALLBACK c) override {return surface->EnumOverlayZOrders(a,b,c);}
    HRESULT __stdcall Flip(LPDIRECTDRAWSURFACE a,DWORD b) override {HardwareFrameBridge::ObserveDisplayWrite(nullptr);return surface->Flip(a,b);}
    HRESULT __stdcall GetAttachedSurface(LPDDSCAPS a,LPDIRECTDRAWSURFACE* b) override {return surface->GetAttachedSurface(a,b);}
    HRESULT __stdcall GetBltStatus(DWORD a) override {return surface->GetBltStatus(a);}
    HRESULT __stdcall GetCaps(LPDDSCAPS a) override {return surface->GetCaps(a);}
    HRESULT __stdcall GetClipper(LPDIRECTDRAWCLIPPER* a) override {return surface->GetClipper(a);}
    HRESULT __stdcall GetColorKey(DWORD a,LPDDCOLORKEY b) override {return surface->GetColorKey(a,b);}
    HRESULT __stdcall GetDC(HDC* a) override {HardwareFrameBridge::ObserveDisplayWrite(nullptr);return surface->GetDC(a);}
    HRESULT __stdcall GetFlipStatus(DWORD a) override {return surface->GetFlipStatus(a);}
    HRESULT __stdcall GetOverlayPosition(LPLONG a,LPLONG b) override {return surface->GetOverlayPosition(a,b);}
    HRESULT __stdcall GetPalette(LPDIRECTDRAWPALETTE* a) override {return surface->GetPalette(a);}
    HRESULT __stdcall GetPixelFormat(LPDDPIXELFORMAT a) override {return surface->GetPixelFormat(a);}
    HRESULT __stdcall GetSurfaceDesc(LPDDSURFACEDESC a) override {return surface->GetSurfaceDesc(a);}
    HRESULT __stdcall Initialize(LPDIRECTDRAW a,LPDDSURFACEDESC b) override {HardwareFrameBridge::ObserveDisplayWrite(nullptr);return surface->Initialize(a,b);}
    HRESULT __stdcall IsLost() override {return surface->IsLost();}
    HRESULT __stdcall Lock(LPRECT a,LPDDSURFACEDESC b,DWORD c,HANDLE d) override {if(!(c&DDLOCK_READONLY))HardwareFrameBridge::ObserveDisplayWrite(a);return surface->Lock(a,b,c,d);}
    HRESULT __stdcall ReleaseDC(HDC a) override {return surface->ReleaseDC(a);}
    HRESULT __stdcall Restore() override {HardwareFrameBridge::ObserveDisplayWrite(nullptr);return surface->Restore();}
    HRESULT __stdcall SetClipper(LPDIRECTDRAWCLIPPER a) override {return surface->SetClipper(a);}
    HRESULT __stdcall SetColorKey(DWORD a,LPDDCOLORKEY b) override {return surface->SetColorKey(a,b);}
    HRESULT __stdcall SetOverlayPosition(LONG a,LONG b) override {HardwareFrameBridge::ObserveDisplayWrite(nullptr);return surface->SetOverlayPosition(a,b);}
    HRESULT __stdcall SetPalette(LPDIRECTDRAWPALETTE a) override {return surface->SetPalette(a);}
    HRESULT __stdcall Unlock(LPVOID a) override {return surface->Unlock(a);}
    HRESULT __stdcall UpdateOverlay(LPRECT a,LPDIRECTDRAWSURFACE b,LPRECT c,DWORD d,LPDDOVERLAYFX e) override {HardwareFrameBridge::ObserveDisplayWrite(nullptr);return surface->UpdateOverlay(a,b,c,d,e);}
    HRESULT __stdcall UpdateOverlayDisplay(DWORD a) override {HardwareFrameBridge::ObserveDisplayWrite(nullptr);return surface->UpdateOverlayDisplay(a);}
    HRESULT __stdcall UpdateOverlayZOrder(DWORD a,LPDIRECTDRAWSURFACE b) override {HardwareFrameBridge::ObserveDisplayWrite(nullptr);return surface->UpdateOverlayZOrder(a,b);}
};
