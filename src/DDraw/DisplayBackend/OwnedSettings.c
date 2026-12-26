#include "../config.h"
#include "OwnedSettings.h"
#include "cnc-ddraw/inc/config.h"
#include "cnc-ddraw/inc/dd.h"
#include "cnc-ddraw/inc/dllmain.h"
#include "cnc-ddraw/inc/mouse.h"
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
static UINT apply_message;
static char settings_file[MAX_PATH];
static volatile LONG shader_result, backend_fallback, active_scale_filter;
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
 if(nextDevmode && !prevDevmode)mouse_unlock();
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
 }
 else if(!nextDevmode && g_mouse_locked)
 {
  mouse_unlock();
  mouse_lock();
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
 g_config.vsync=TRUE;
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
 memcpy(live_palette,bgr256,sizeof(live_palette));
 live_palette_valid=TRUE;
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
 AcquireSRWLockExclusive(&settings_lock);
 if(queued)last_error=ERROR_CANCELLED;
 queued=FALSE;committing=FALSE;
 ReleaseSRWLockExclusive(&settings_lock);
}
