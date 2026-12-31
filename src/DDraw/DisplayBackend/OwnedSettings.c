#include "../config.h"
#include "OwnedSettings.h"
#include "cnc-ddraw/inc/config.h"
#include "cnc-ddraw/inc/dd.h"
#include "cnc-ddraw/inc/dllmain.h"
#include "cnc-ddraw/inc/hook.h"
#include "cnc-ddraw/inc/mouse.h"
#include <limits.h>
#include <stdio.h>
#include <string.h>
#ifdef TDRAW_DISPLAY_SETTINGS_TEST
extern BOOL WINAPI TDrawSettingsTestPost(HWND,UINT,WPARAM,LPARAM);
#define SETTINGS_POST TDrawSettingsTestPost
#else
#define SETTINGS_POST PostMessageA
#endif
static SRWLOCK settings_lock=SRWLOCK_INIT;
static SRWLOCK palette_lock=SRWLOCK_INIT;
static DWORD live_palette[256];
static BOOL live_palette_valid;
static DWORD live_palette_version;
static UINT apply_message;
static UINT hw_cursor_clear_message;
static char settings_file[MAX_PATH];
static volatile LONG shader_result, backend_fallback, active_scale_filter;
typedef struct HwCursorEntry
{
 unsigned long long serial;
 DWORD palVersion;
 unsigned width,height;
 int hotX,hotY;
 HCURSOR cursor;
} HwCursorEntry;
static HwCursorEntry hw_cursor_cache[64];
static unsigned hw_cursor_next;
static volatile PVOID active_hw_cursor;
static volatile LONG hw_cursor_active_flag;
static volatile LONG hw_cursor_pending_clear;
static volatile LONG hw_cursor_gen;
static volatile LONG hw_cursor_clear_gen;
static HCURSOR last_applied_hw_cursor;
static BOOL hw_cursor_visible;
#if HARDWARE_RENDERER_ENABLE
static int startup_backend=TDRAW_BACKEND_VULKAN, requested_backend=TDRAW_BACKEND_VULKAN;
#else
static int startup_backend, requested_backend;
#endif
static TDrawDisplaySettings pending_settings,commit_settings;
static BOOL queued,committing;
static DWORD last_error,applied;

static int MigrateLegacyShaderPath(const char* path)
{
 char lower[MAX_PATH];
 size_t n=0;
 if(!path || !path[0])return TDRAW_SHADER_CATMULL_ROM;
 for(;path[n] && n+1<sizeof(lower);++n)
  lower[n]=(path[n]>='A' && path[n]<='Z')?(char)(path[n]+32):path[n];
 lower[n]=0;
 if(strstr(lower,"dedither"))return TDRAW_SHADER_JINC2_DEDITHER;
 if(strstr(lower,"lanczos"))return TDRAW_SHADER_LANCZOS2;
 if(strstr(lower,"sharp-bilinear"))return TDRAW_SHADER_SHARP_BILINEAR;
 if(strstr(lower,"nearest"))return TDRAW_SHADER_NEAREST;
 if(strstr(lower,"catmull"))return TDRAW_SHADER_CATMULL_ROM;
 if(strstr(lower,"bilinear"))return TDRAW_SHADER_BILINEAR;
 return TDRAW_SHADER_CATMULL_ROM;
}
static BOOL ValidShader(const TDrawDisplaySettings* s)
{
 return s->shaderMode>=0 && s->shaderMode<TDRAW_SHADER_COUNT && !s->shaderPath[0];
}
static BOOL ValidSettings(const TDrawDisplaySettings* s)
{
 return s && s->size==sizeof(*s) && s->abi==TDRAW_DISPLAY_SETTINGS_ABI && s->mode>=0 && s->mode<=3 && s->scaling>=0 && s->scaling<=2 &&
  s->maxfps>=-1 && s->maxfps<=1000 && (s->width==0 || (s->width>=320 && s->width<=8192)) && (s->height==0 || (s->height>=200 && s->height<=8192)) &&
  (s->vsync==FALSE || s->vsync==TRUE) && (s->border==FALSE || s->border==TRUE) &&
  (s->lockCursor==FALSE || s->lockCursor==TRUE) && (s->adjMouse==FALSE || s->adjMouse==TRUE) &&
  (s->graphicsBackend==TDRAW_BACKEND_OPENGL || s->graphicsBackend==TDRAW_BACKEND_VULKAN) && ValidShader(s);
}
static BOOL SavedPosVisible(int x,int y)
{
 if(x==-32000 || y==-32000 || x<-16384 || x>16384 || y<-16384 || y>16384)return FALSE;
 POINT pt={x+32,y+32};
 return MonitorFromPoint(pt,MONITOR_DEFAULTTONULL)!=NULL;
}
static void ApplyLiveMouseSettings(BOOL lockCursor,BOOL adjMouse)
{
 BOOL prevDevmode=g_config.devmode;
 BOOL nextDevmode=!lockCursor;
 if(nextDevmode && !prevDevmode)
 {
  mouse_unlock();
  last_applied_hw_cursor=NULL;
 }
 g_config.devmode=nextDevmode;
 g_config.adjmouse=adjMouse;
 g_ddraw.mouse.adjust=!g_config.lock_mouse_top_left &&
  (g_config.adjmouse ||
   (g_ddraw.width && g_ddraw.render.viewport.width<(int)g_ddraw.width) ||
   (g_ddraw.height && g_ddraw.render.viewport.height<(int)g_ddraw.height));
 g_ddraw.mouse.rc.left=g_ddraw.mouse.x_adjust;
 g_ddraw.mouse.rc.top=g_ddraw.mouse.y_adjust;
 g_ddraw.mouse.rc.right=(g_ddraw.mouse.adjust?g_ddraw.render.viewport.width:(int)g_ddraw.width)+g_ddraw.mouse.x_adjust;
 g_ddraw.mouse.rc.bottom=(g_ddraw.mouse.adjust?g_ddraw.render.viewport.height:(int)g_ddraw.height)+g_ddraw.mouse.y_adjust;
 if(!nextDevmode && prevDevmode)
 {
  mouse_lock();
  last_applied_hw_cursor=NULL;
  hw_cursor_visible=FALSE;
 }
 else if(!nextDevmode && g_mouse_locked)
 {
  mouse_unlock();
  mouse_lock();
  last_applied_hw_cursor=NULL;
  hw_cursor_visible=FALSE;
 }
 if(g_ddraw.render.viewport.width>0 && g_ddraw.render.viewport.height>0 &&
    (g_ddraw.render.viewport.width!=(int)g_ddraw.width || g_ddraw.render.viewport.height!=(int)g_ddraw.height) &&
    !g_ddraw.mouse.adjust)
 {
  TDrawDisplayClearHardwareCursor();
 }
}
static TDrawDisplaySettings ReadCurrent(void)
{
 TDrawDisplaySettings s={sizeof(s),TDRAW_DISPLAY_SETTINGS_ABI};
 s.mode=g_config.windowed?(g_config.fullscreen?1:g_config.owned_native_window?3:0):2;
 s.scaling=g_config.boxing?2:(g_config.maintas || g_config.aspect_ratio[0]?1:0);s.maxfps=g_config.maxfps;
 s.width=g_config.window_rect.right;s.height=g_config.window_rect.bottom;s.vsync=g_config.vsync;s.border=g_config.border;
 s.graphicsBackend=requested_backend;
 s.shaderMode=g_config.owned_shader_mode;
 if(s.shaderMode<0 || s.shaderMode>=TDRAW_SHADER_COUNT)s.shaderMode=TDRAW_SHADER_CATMULL_ROM;
 s.lockCursor=!g_config.devmode;
 s.adjMouse=g_config.adjmouse?TRUE:FALSE;
 s.posX=g_config.window_rect.left;
 s.posY=g_config.window_rect.top;
 return s;
}
static void SetCurrent(const TDrawDisplaySettings* s)
{
 g_config.windowed=s->mode!=2;g_config.fullscreen=s->mode==1 || s->mode==2;
 g_config.owned_native_window=s->mode==3;
 g_config.maintas=s->scaling==1;g_config.boxing=s->scaling==2;g_config.aspect_ratio[0]=0;
 g_config.maxfps=s->maxfps;g_config.vsync=s->vsync;g_config.border=s->border;
 g_config.window_rect.right=s->width;g_config.window_rect.bottom=s->height;
 g_config.window_rect.left=SavedPosVisible(s->posX,s->posY)?s->posX:-32000;
 g_config.window_rect.top=SavedPosVisible(s->posX,s->posY)?s->posY:-32000;
 g_config.window_state=-1;g_config.upscaled_state=-1;
 g_config.devmode=!s->lockCursor;
 g_config.adjmouse=s->adjMouse?TRUE:FALSE;
 requested_backend=s->graphicsBackend;
 g_config.owned_shader_mode=s->shaderMode;
 g_config.shader[0]=0;
 InterlockedExchange(&active_scale_filter,s->shaderMode);
 InterlockedExchange(&shader_result,0);
}
void TDrawDisplaySettingsInitialize(const char* iniPath)
{
 if(!iniPath || strlen(iniPath)>=MAX_PATH)return;
 strcpy_s(settings_file,sizeof(settings_file),iniPath);
 g_config.shader[0]=0;
 g_config.owned_shader_mode=TDRAW_SHADER_CATMULL_ROM;
 InterlockedExchange(&active_scale_filter,TDRAW_SHADER_CATMULL_ROM);
 apply_message=RegisterWindowMessageA("TDraw.OwnedDisplay.ApplySettings.v1");
 hw_cursor_clear_message=RegisterWindowMessageA("TDraw.OwnedDisplay.ClearHwCursor.v1");
 // All display/compatibility settings belong exclusively to TDraw's INI
 // (ddraw.ini is no longer read or written in owned-display builds).
 g_config.save_settings=0;
 g_config.singlecpu=FALSE;
 g_config.maxgameticks=-1;
 g_config.minfps=0;
 g_config.noactivateapp=FALSE;
 g_config.nonexclusive=FALSE;
 g_config.lock_surfaces=TRUE;
 g_config.max_resolutions=32;
 g_config.resolutions=0;
 g_config.fixchilds=2;
 g_config.toggle_borderless=TRUE;
 g_config.resizable=TRUE;
 g_config.hotkeys.screenshot=0;
 GameHandlesClose=TRUE;
 // Clean fresh-install defaults when [TDrawDisplay] is not yet present.
 g_config.windowed=TRUE;
 g_config.fullscreen=TRUE;
 g_config.owned_native_window=FALSE;
 g_config.maintas=TRUE;
 g_config.boxing=FALSE;
 g_config.vsync=FALSE;
 g_config.border=TRUE;
 g_config.devmode=FALSE;
 g_config.adjmouse=FALSE;
 g_config.window_rect.left=-32000;
 g_config.window_rect.top=-32000;
 g_config.window_rect.right=0;
 g_config.window_rect.bottom=0;
#if HARDWARE_RENDERER_ENABLE
 requested_backend=TDRAW_BACKEND_VULKAN;
#else
 requested_backend=TDRAW_BACKEND_OPENGL;
#endif
 if(GetPrivateProfileIntA("TDrawDisplay","Version",0,settings_file)==1)
 {
  TDrawDisplaySettings s=ReadCurrent();
  char legacyPath[MAX_PATH]={0};
#define READ(field,key) s.field=GetPrivateProfileIntA("TDrawDisplay",key,s.field,settings_file)
  READ(mode,"Mode");READ(scaling,"Scaling");READ(width,"Width");READ(height,"Height");READ(vsync,"VSync");READ(border,"WindowBorder");
  READ(shaderMode,"ShaderMode");
  READ(graphicsBackend,"GraphicsBackend");
  READ(lockCursor,"LockCursor");
  READ(adjMouse,"AdjustMouse");
  READ(posX,"PosX");
  READ(posY,"PosY");
#undef READ
  s.lockCursor=s.lockCursor!=0?TRUE:FALSE;
  s.adjMouse=s.adjMouse!=0?TRUE:FALSE;
  GetPrivateProfileStringA("TDrawDisplay","ShaderPath","",legacyPath,sizeof(legacyPath),settings_file);
  if(legacyPath[0])s.shaderMode=MigrateLegacyShaderPath(legacyPath);
  if(s.shaderMode<0 || s.shaderMode>=TDRAW_SHADER_COUNT)s.shaderMode=TDRAW_SHADER_CATMULL_ROM;
  s.shaderPath[0]=0;
  if(s.graphicsBackend!=TDRAW_BACKEND_VULKAN)s.graphicsBackend=TDRAW_BACKEND_OPENGL;
  if(ValidSettings(&s))SetCurrent(&s);else last_error=ERROR_INVALID_DATA;
 }
 // Public output controls follow the display refresh rate.
 g_config.maxfps=-1;
 startup_backend=requested_backend;
 strcpy_s(g_config.renderer,sizeof(g_config.renderer),"opengl");
}
int TDrawDisplayStartupBackend(void)
{
 return startup_backend;
}
void TDrawDisplayBackendFallback(DWORD reason)
{
 InterlockedExchange(&backend_fallback,reason);
}
int TDrawDisplayScaleFilter(void)
{
 LONG filter=InterlockedCompareExchange(&active_scale_filter,0,0);
 return (filter>=0 && filter<TDRAW_SHADER_COUNT)?(int)filter:TDRAW_SHADER_CATMULL_ROM;
}
void TDrawDisplayUpdatePalette(const DWORD* bgr256)
{
 if(!bgr256)return;
 AcquireSRWLockExclusive(&palette_lock);
 if(!live_palette_valid || memcmp(live_palette,bgr256,sizeof(live_palette))!=0)
 {
  memcpy(live_palette,bgr256,sizeof(live_palette));
  live_palette_valid=TRUE;
  ++live_palette_version;
 }
 ReleaseSRWLockExclusive(&palette_lock);
}
BOOL TDrawDisplayCopyPalette(DWORD* out256)
{
 BOOL valid;
 if(!out256)return FALSE;
 AcquireSRWLockShared(&palette_lock);
 valid=live_palette_valid;
 if(valid)memcpy(out256,live_palette,sizeof(live_palette));
 ReleaseSRWLockShared(&palette_lock);
 return valid;
}
HCURSOR TDrawDisplayGetHardwareCursor(void)
{
 return (HCURSOR)InterlockedCompareExchangePointer(&active_hw_cursor,NULL,NULL);
}
const volatile LONG* TDrawDisplayHardwareCursorFlag(void)
{
 return &hw_cursor_active_flag;
}
LONG TDrawDisplayHardwareCursorGen(void)
{
 return InterlockedCompareExchange(&hw_cursor_gen,0,0);
}
void TDrawDisplayRequestHardwareCursorClear(LONG expectedGen)
{
 InterlockedExchange(&hw_cursor_clear_gen,expectedGen);
 InterlockedExchange(&hw_cursor_pending_clear,1);
 if(hw_cursor_clear_message && g_ddraw.hwnd)
  SETTINGS_POST(g_ddraw.hwnd,hw_cursor_clear_message,0,0);
}
void TDrawDisplayClearHardwareCursor(void)
{
 InterlockedExchange(&hw_cursor_pending_clear,0);
 InterlockedExchange(&hw_cursor_clear_gen,0);
 InterlockedExchange(&hw_cursor_active_flag,0);
 InterlockedExchangePointer(&active_hw_cursor,NULL);
 last_applied_hw_cursor=NULL;
 if(!hw_cursor_visible)return;
 hw_cursor_visible=FALSE;
 if((g_mouse_locked || g_config.devmode) && real_ShowCursor)
 {
  int game_count=(int)InterlockedCompareExchange((LONG*)&g_ddraw.show_cursor_count,0,0);
  int cur_count=real_ShowCursor(TRUE)-1;
  int tries=0;
  real_ShowCursor(FALSE);
  while(cur_count>game_count && ++tries<32)cur_count=real_ShowCursor(FALSE);
  tries=0;
  while(cur_count<game_count && ++tries<32)cur_count=real_ShowCursor(TRUE);
  if(real_SetCursor)
   real_SetCursor((HCURSOR)(LONG_PTR)InterlockedCompareExchange((LONG*)&g_ddraw.old_cursor,0,0));
 }
 else if(real_SetCursor)
 {
  real_SetCursor(LoadCursor(NULL,IDC_ARROW));
 }
}
static HCURSOR BuildHardwareCursor(const BYTE* pixels,unsigned width,unsigned height,BYTE key,
 unsigned dstW,unsigned dstH,int dstHotX,int dstHotY,const DWORD* pal)
{
 BITMAPV5HEADER bi;
 void* bits=NULL;
 HBITMAP hColor=NULL,hMask=NULL;
 BYTE maskBuf[128*16];
 unsigned maskStride=((dstW+15u)/16u)*2u;
 unsigned y,x;
 ICONINFO ii;
 HCURSOR cursor=NULL;
 if(!dstW || !dstH || dstW>128 || dstH>128 || maskStride*dstH>sizeof(maskBuf))return NULL;
 memset(&bi,0,sizeof(bi));
 bi.bV5Size=sizeof(bi);
 bi.bV5Width=(LONG)dstW;
 bi.bV5Height=-(LONG)dstH;
 bi.bV5Planes=1;
 bi.bV5BitCount=32;
 bi.bV5Compression=BI_BITFIELDS;
 bi.bV5RedMask=0x00FF0000u;
 bi.bV5GreenMask=0x0000FF00u;
 bi.bV5BlueMask=0x000000FFu;
 bi.bV5AlphaMask=0xFF000000u;
 hColor=CreateDIBSection(NULL,(const BITMAPINFO*)&bi,DIB_RGB_COLORS,&bits,NULL,0);
 if(!hColor || !bits){if(hColor)DeleteObject(hColor);return NULL;}
 memset(maskBuf,0,maskStride*dstH);
 if(dstW==width && dstH==height)
 {
  for(y=0;y<dstH;++y)
  {
   DWORD* dstRow=(DWORD*)bits+(size_t)y*dstW;
   const BYTE* srcRow=pixels+(size_t)y*width;
   BYTE* mRow=maskBuf+(size_t)y*maskStride;
   for(x=0;x<dstW;++x)
   {
    BYTE idx=srcRow[x];
    if(idx==key)
    {
     dstRow[x]=0;
     mRow[x>>3]|=(BYTE)(0x80u>>(x&7u));
    }
    else
    {
     DWORD c=pal[idx];
     dstRow[x]=0xFF000000u|((c&0x000000FFu)<<16)|(c&0x0000FF00u)|((c&0x00FF0000u)>>16);
    }
   }
  }
 }
 else
 {
  for(y=0;y<dstH;++y)
  {
   float fy=((float)y+0.5f)*(float)height/(float)dstH-0.5f;
   int y0=(int)(fy<0.0f?0.0f:fy);
   int y1=y0+1<(int)height?y0+1:(int)height-1;
   float wy=fy-(float)y0;
   if(wy<0.0f)wy=0.0f;
   if(wy>1.0f)wy=1.0f;
   DWORD* dstRow=(DWORD*)bits+(size_t)y*dstW;
   const BYTE* row0=pixels+(size_t)y0*width;
   const BYTE* row1=pixels+(size_t)y1*width;
   BYTE* mRow=maskBuf+(size_t)y*maskStride;
   for(x=0;x<dstW;++x)
   {
    float fx=((float)x+0.5f)*(float)width/(float)dstW-0.5f;
    int x0=(int)(fx<0.0f?0.0f:fx);
    int x1=x0+1<(int)width?x0+1:(int)width-1;
    float wx=fx-(float)x0;
    float w00,w10,w01,w11,sumA=0.0f,sumR=0.0f,sumG=0.0f,sumB=0.0f;
    BYTE s[4];
    float w[4];
    int k;
    if(wx<0.0f)wx=0.0f;
    if(wx>1.0f)wx=1.0f;
    w00=(1.0f-wx)*(1.0f-wy);
    w10=wx*(1.0f-wy);
    w01=(1.0f-wx)*wy;
    w11=wx*wy;
    s[0]=row0[x0];s[1]=row0[x1];s[2]=row1[x0];s[3]=row1[x1];
    w[0]=w00;w[1]=w10;w[2]=w01;w[3]=w11;
    for(k=0;k<4;++k)
    {
     if(s[k]!=key)
     {
      DWORD c=pal[s[k]];
      float r=(float)(c&0xFFu);
      float g=(float)((c>>8)&0xFFu);
      float b=(float)((c>>16)&0xFFu);
      sumA+=w[k];
      sumR+=w[k]*r;
      sumG+=w[k]*g;
      sumB+=w[k]*b;
     }
    }
    if(sumA<0.02f)
    {
     dstRow[x]=0;
     mRow[x>>3]|=(BYTE)(0x80u>>(x&7u));
    }
    else
    {
     DWORD a=(DWORD)(sumA*255.0f+0.5f);
     DWORD r=(DWORD)(sumR/sumA+0.5f);
     DWORD g=(DWORD)(sumG/sumA+0.5f);
     DWORD b=(DWORD)(sumB/sumA+0.5f);
     if(a>255u)a=255u;
     if(r>255u)r=255u;
     if(g>255u)g=255u;
     if(b>255u)b=255u;
     dstRow[x]=(a<<24)|(r<<16)|(g<<8)|b;
     if(a<128u)mRow[x>>3]|=(BYTE)(0x80u>>(x&7u));
    }
   }
  }
 }
 hMask=CreateBitmap((int)dstW,(int)dstH,1,1,maskBuf);
 if(hMask)
 {
  memset(&ii,0,sizeof(ii));
  ii.fIcon=FALSE;
  ii.xHotspot=(DWORD)dstHotX;
  ii.yHotspot=(DWORD)dstHotY;
  ii.hbmMask=hMask;
  ii.hbmColor=hColor;
  cursor=(HCURSOR)CreateIconIndirect(&ii);
  DeleteObject(hMask);
 }
 DeleteObject(hColor);
 return cursor;
}
BOOL TDrawDisplaySetHardwareCursor(unsigned long long serial,const BYTE* pixels,unsigned width,unsigned height,BYTE key,int hotX,int hotY)
{
 DWORD pal[256];
 DWORD palVer=0;
 BOOL palValid=FALSE;
 float sx=1.0f,sy=1.0f;
 unsigned dstW,dstH,i;
 int dstHotX,dstHotY;
 HCURSOR cursor=NULL;
 BOOL needShow=FALSE;
 if(!g_ddraw.ref || !g_ddraw.hwnd || !g_ddraw.width || !g_ddraw.height ||
    g_ddraw.render.viewport.width<=0 || g_ddraw.render.viewport.height<=0 ||
    g_ddraw.bnet_active || g_ddraw.child_window_exists ||
    (!g_mouse_locked && !g_config.devmode) ||
    !real_GetForegroundWindow || real_GetForegroundWindow()!=g_ddraw.hwnd || IsIconic(g_ddraw.hwnd))
 {
  TDrawDisplayClearHardwareCursor();
  return FALSE;
 }
 // When the viewport is scaled and AdjustMouse is disabled, cnc-ddraw clips
 // the OS cursor to unscaled game coordinates [0..width) x [0..height), which
 // do not match the upscaled viewport; keep TA's scaled software cursor.
 if((g_ddraw.render.viewport.width!=(int)g_ddraw.width ||
     g_ddraw.render.viewport.height!=(int)g_ddraw.height) && !g_ddraw.mouse.adjust)
 {
  TDrawDisplayClearHardwareCursor();
  return FALSE;
 }
 if(!pixels || !width || !height || width>128 || height>128 ||
    hotX<-4 || hotY<-4 || hotX>(int)width+4 || hotY>(int)height+4)
 {
  return FALSE;
 }
 AcquireSRWLockShared(&palette_lock);
 palValid=live_palette_valid;
 palVer=live_palette_version;
 if(palValid)memcpy(pal,live_palette,sizeof(pal));
 ReleaseSRWLockShared(&palette_lock);
 if(!palValid)return FALSE;
 if(g_ddraw.render.viewport.width>0 && g_ddraw.render.viewport.height>0)
 {
  sx=(float)g_ddraw.render.viewport.width/(float)g_ddraw.width;
  sy=(float)g_ddraw.render.viewport.height/(float)g_ddraw.height;
 }
 dstW=(unsigned)(width*sx+0.5f);
 dstH=(unsigned)(height*sy+0.5f);
 if(!dstW || !dstH || dstW>128 || dstH>128)return FALSE;
 dstHotX=(int)(hotX*sx+0.5f);
 dstHotY=(int)(hotY*sy+0.5f);
 if(dstHotX<0)dstHotX=0;
 if(dstHotY<0)dstHotY=0;
 if(dstHotX>=(int)dstW)dstHotX=(int)dstW-1;
 if(dstHotY>=(int)dstH)dstHotY=(int)dstH-1;
 for(i=0;i<64;++i)
 {
  if(hw_cursor_cache[i].cursor && hw_cursor_cache[i].serial==serial && hw_cursor_cache[i].palVersion==palVer &&
     hw_cursor_cache[i].width==dstW && hw_cursor_cache[i].height==dstH &&
     hw_cursor_cache[i].hotX==dstHotX && hw_cursor_cache[i].hotY==dstHotY)
  {
   cursor=hw_cursor_cache[i].cursor;
   break;
  }
 }
 if(!cursor)
 {
  unsigned slot=hw_cursor_next&63u;
  HCURSOR built=BuildHardwareCursor(pixels,width,height,key,dstW,dstH,dstHotX,dstHotY,pal);
  if(!built)return FALSE;
  if(hw_cursor_cache[slot].cursor && hw_cursor_cache[slot].cursor==(HCURSOR)InterlockedCompareExchangePointer(&active_hw_cursor,NULL,NULL))
   slot=(slot+1u)&63u;
  if(hw_cursor_cache[slot].cursor)DestroyIcon(hw_cursor_cache[slot].cursor);
  hw_cursor_cache[slot].serial=serial;
  hw_cursor_cache[slot].palVersion=palVer;
  hw_cursor_cache[slot].width=dstW;
  hw_cursor_cache[slot].height=dstH;
  hw_cursor_cache[slot].hotX=dstHotX;
  hw_cursor_cache[slot].hotY=dstHotY;
  hw_cursor_cache[slot].cursor=built;
  hw_cursor_next=(slot+1u)&63u;
  cursor=built;
 }
 InterlockedExchange(&hw_cursor_pending_clear,0);
 InterlockedExchange(&hw_cursor_clear_gen,0);
 if(!hw_cursor_visible)
 {
  LONG g=InterlockedIncrement(&hw_cursor_gen);
  if(!g)InterlockedIncrement(&hw_cursor_gen);
 }
 InterlockedExchangePointer(&active_hw_cursor,cursor);
 InterlockedExchange(&hw_cursor_active_flag,1);
 needShow=!hw_cursor_visible;
 if(!needShow && real_GetCursorInfo)
 {
  CURSORINFO ci;
  ci.cbSize=sizeof(ci);
  if(real_GetCursorInfo(&ci) && !(ci.flags&CURSOR_SHOWING))needShow=TRUE;
 }
 if(needShow && real_ShowCursor)
 {
  int tries=0;
  while(real_ShowCursor(TRUE)<0 && ++tries<32);
 }
 if(needShow || last_applied_hw_cursor!=cursor)
 {
  BOOL inClient=g_mouse_locked;
  if(!inClient && real_GetCursorPos && real_GetClientRect && real_MapWindowPoints)
  {
   POINT pt={0,0};
   RECT rc={0,0,0,0};
   if(real_GetCursorPos(&pt) && real_GetClientRect(g_ddraw.hwnd,&rc))
   {
    real_MapWindowPoints(g_ddraw.hwnd,HWND_DESKTOP,(LPPOINT)&rc,2);
    inClient=PtInRect(&rc,pt);
   }
  }
  if(inClient)
  {
   if(real_SetCursor)real_SetCursor(cursor);
   last_applied_hw_cursor=cursor;
  }
  else
  {
   last_applied_hw_cursor=NULL;
  }
 }
 hw_cursor_visible=TRUE;
 return TRUE;
}
BOOL WINAPI TDrawOwnedDisplayGetSettings(TDrawDisplaySettings* settings,TDrawDisplaySettingsStatus* status)
{
 if(!settings || settings->size!=sizeof(*settings) || settings->abi!=TDRAW_DISPLAY_SETTINGS_ABI ||
  (status && (status->size!=sizeof(*status) || status->abi!=TDRAW_DISPLAY_SETTINGS_ABI)))return FALSE;
 AcquireSRWLockShared(&settings_lock);*settings=queued?pending_settings:ReadCurrent();
 if(status){status->pending=queued;status->lastError=last_error;status->applied=applied;status->shaderResult=InterlockedCompareExchange(&shader_result,0,0);
  status->backendFallback=InterlockedCompareExchange(&backend_fallback,0,0);
  status->activeBackend=status->backendFallback?TDRAW_BACKEND_OPENGL:startup_backend;
  status->backendRestartRequired=settings->graphicsBackend!=startup_backend && settings->graphicsBackend!=status->activeBackend;}
 ReleaseSRWLockShared(&settings_lock);return TRUE;
}
BOOL WINAPI TDrawOwnedDisplayRequestSettings(const TDrawDisplaySettings* settings)
{
 if(!ValidSettings(settings)){SetLastError(ERROR_INVALID_PARAMETER);return FALSE;}
 if(!apply_message || !g_ddraw.ref || !g_ddraw.hwnd || !g_ddraw.width || !g_ddraw.height){SetLastError(ERROR_NOT_READY);return FALSE;}
 AcquireSRWLockExclusive(&settings_lock);
 if(queued){ReleaseSRWLockExclusive(&settings_lock);SetLastError(ERROR_BUSY);return FALSE;}
 pending_settings=*settings;queued=TRUE;last_error=0;
 ReleaseSRWLockExclusive(&settings_lock);
 if(!SETTINGS_POST(g_ddraw.hwnd,apply_message,0,0))
 {
  DWORD error=GetLastError();AcquireSRWLockExclusive(&settings_lock);queued=FALSE;last_error=error;ReleaseSRWLockExclusive(&settings_lock);SetLastError(error);return FALSE;
 }
 return TRUE;
}
// Called by dd_SetDisplayMode after the previous render thread has stopped.
// No live configuration write races the renderer, and no settings lock is held
// across the thread join or OpenGL context recreation.
void TDrawDisplaySettingsCommit(void)
{
 if(committing){SetCurrent(&commit_settings);committing=FALSE;}
}
static BOOL SaveSettings(const TDrawDisplaySettings* s)
{
 if(!settings_file[0])return FALSE;
 char section[768];char* at=section;size_t left=sizeof(section);
#define WRITE(field,key) {int n=sprintf_s(at,left,key "=%d",s->field);if(n<0 || (size_t)n+1>=left)return FALSE;at+=n+1;left-=n+1;}
 WRITE(graphicsBackend,"GraphicsBackend");
 WRITE(shaderMode,"ShaderMode");
 WRITE(mode,"Mode");WRITE(scaling,"Scaling");WRITE(width,"Width");WRITE(height,"Height");WRITE(vsync,"VSync");WRITE(border,"WindowBorder");
 WRITE(lockCursor,"LockCursor");WRITE(adjMouse,"AdjustMouse");
 WRITE(posX,"PosX");WRITE(posY,"PosY");
#undef WRITE
 int n=sprintf_s(at,left,"ShaderPath=%s",s->shaderPath);
 if(n<0 || (size_t)n+12>=left)return FALSE;
 at+=n+1;left-=n+1;
 strcpy_s(at,left,"Version=1");at+=strlen(at)+1;*at=0;
 return WritePrivateProfileSectionA("TDrawDisplay",section,settings_file);
}
void TDrawDisplaySaveWindowPosition(void)
{
 if(!settings_file[0] || !g_config.windowed || g_config.fullscreen)return;
 if(!SavedPosVisible(g_config.window_rect.left,g_config.window_rect.top))return;
 TDrawDisplaySettings s=ReadCurrent();
 s.posX=g_config.window_rect.left;
 s.posY=g_config.window_rect.top;
 SaveSettings(&s);
}
BOOL TDrawDisplaySettingsMessage(HWND window,UINT message)
{
 if(hw_cursor_clear_message && message==hw_cursor_clear_message)
 {
  if(InterlockedExchange(&hw_cursor_pending_clear,0))
  {
   LONG expected=InterlockedExchange(&hw_cursor_clear_gen,0);
   if(expected==0 || expected==InterlockedCompareExchange(&hw_cursor_gen,0,0))
    TDrawDisplayClearHardwareCursor();
  }
  return TRUE;
 }
 if(!apply_message || message!=apply_message)return FALSE;
 AcquireSRWLockExclusive(&settings_lock);
 if(!queued){ReleaseSRWLockExclusive(&settings_lock);return TRUE;}
 if(window!=g_ddraw.hwnd || !g_ddraw.ref){queued=FALSE;last_error=ERROR_INVALID_WINDOW_HANDLE;ReleaseSRWLockExclusive(&settings_lock);return TRUE;}
 TDrawDisplaySettings next=pending_settings,previous=ReadCurrent();
 ReleaseSRWLockExclusive(&settings_lock);
 // Preserve the live window position when callers do not explicitly override it.
 next.posX=previous.posX;
 next.posY=previous.posY;
 if(!memcmp(&next,&previous,sizeof(next)))
 {
  AcquireSRWLockExclusive(&settings_lock);
  queued=FALSE;last_error=0;++applied;
  ReleaseSRWLockExclusive(&settings_lock);
  return TRUE;
 }
 // Changing only the provider stages it for next launch, and changing only
 // scaling filter / mouse options updates atomically with zero swapchain reset.
 {
  TDrawDisplaySettings check=previous;
  BOOL backendOnly=next.graphicsBackend!=previous.graphicsBackend;
  BOOL filterOnly=next.shaderMode!=previous.shaderMode &&
   startup_backend==TDRAW_BACKEND_VULKAN && !InterlockedCompareExchange(&backend_fallback,0,0);
  BOOL mouseOnly=next.lockCursor!=previous.lockCursor || next.adjMouse!=previous.adjMouse;
  if(backendOnly)check.graphicsBackend=next.graphicsBackend;
  if(filterOnly)check.shaderMode=next.shaderMode;
  if(mouseOnly){check.lockCursor=next.lockCursor;check.adjMouse=next.adjMouse;}
  if((backendOnly || filterOnly || mouseOnly) && !memcmp(&next,&check,sizeof(next)))
  {
   BOOL saved=SaveSettings(&next);
   AcquireSRWLockExclusive(&settings_lock);
   if(saved)
   {
    if(backendOnly)requested_backend=next.graphicsBackend;
    if(filterOnly)
    {
     g_config.owned_shader_mode=next.shaderMode;
     InterlockedExchange(&active_scale_filter,next.shaderMode);
     InterlockedExchange(&g_ddraw.render.surface_updated,TRUE);
     if(g_ddraw.render.sem)ReleaseSemaphore(g_ddraw.render.sem,1,NULL);
    }
    if(mouseOnly)
    {
     ApplyLiveMouseSettings(next.lockCursor,next.adjMouse);
    }
    ++applied;
   }
   queued=FALSE;last_error=saved?0:ERROR_WRITE_FAULT;
   ReleaseSRWLockExclusive(&settings_lock);
   return TRUE;
  }
 }
 commit_settings=next;committing=TRUE;HRESULT result=dd_SetDisplayMode(0,0,0,0);committing=FALSE;
 DWORD error=0;
 if(FAILED(result))
 {
  commit_settings=previous;committing=TRUE;dd_SetDisplayMode(0,0,0,0);committing=FALSE;error=(DWORD)result;
 }
 else if(!SaveSettings(&next))error=ERROR_WRITE_FAULT;
 AcquireSRWLockExclusive(&settings_lock);queued=FALSE;last_error=error;if(SUCCEEDED(result))++applied;ReleaseSRWLockExclusive(&settings_lock);return TRUE;
}

void TDrawDisplaySettingsShaderResult(BOOL loaded)
{
 InterlockedExchange(&shader_result,loaded?1:2);
}
void TDrawDisplaySettingsSessionEnded(void)
{
 unsigned i;
 TDrawDisplayClearHardwareCursor();
 for(i=0;i<64;++i)
 {
  if(hw_cursor_cache[i].cursor){DestroyIcon(hw_cursor_cache[i].cursor);hw_cursor_cache[i].cursor=NULL;}
 }
 hw_cursor_next=0;
 AcquireSRWLockExclusive(&settings_lock);
 if(queued)last_error=ERROR_CANCELLED;
 queued=FALSE;committing=FALSE;
 ReleaseSRWLockExclusive(&settings_lock);
}
