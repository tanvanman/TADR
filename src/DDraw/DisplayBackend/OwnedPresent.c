#include <string.h>
#include "OwnedPresent.h"
static SRWLOCK callback_lock=SRWLOCK_INIT;
static TDrawDisplayCallbacks callbacks;
static volatile LONG early_rendered,late_rendered,retained,stock_frames;
static volatile LONG surface_uploads,palette_uploads,stock_draws,swaps;
// Disconnect is synchronous: once it returns no callback can still be executing.
// Callers must not connect/disconnect from inside a presentation callback.
BOOL WINAPI TDrawOwnedBackendConnect(const TDrawDisplayCallbacks* next)
{
 if(next && (next->size!=sizeof(*next) || next->abi!=TDRAW_OWNED_DISPLAY_ABI || !next->before || !next->after || !next->owner))return FALSE;
 AcquireSRWLockExclusive(&callback_lock);
 if(next && callbacks.before && (callbacks.owner!=next->owner || callbacks.before!=next->before)) {ReleaseSRWLockExclusive(&callback_lock);return FALSE;}
 if(next)callbacks=*next;else memset(&callbacks,0,sizeof(callbacks));
 ReleaseSRWLockExclusive(&callback_lock);return TRUE;
}
BOOL WINAPI TDrawOwnedBackendGetStatistics(TDrawDisplayStatistics* out)
{
 if(!out || out->size!=sizeof(*out) || out->abi!=TDRAW_OWNED_DISPLAY_ABI)return FALSE;
 out->earlyRendered=InterlockedCompareExchange(&early_rendered,0,0);out->lateRendered=InterlockedCompareExchange(&late_rendered,0,0);
 out->retained=InterlockedCompareExchange(&retained,0,0);out->stockFrames=InterlockedCompareExchange(&stock_frames,0,0);
 out->surfaceUploads=InterlockedCompareExchange(&surface_uploads,0,0);out->paletteUploads=InterlockedCompareExchange(&palette_uploads,0,0);
 out->stockDraws=InterlockedCompareExchange(&stock_draws,0,0);out->swaps=InterlockedCompareExchange(&swaps,0,0);return TRUE;
}
int TDrawDisplayBefore(HDC dc,LONG x,LONG y,LONG width,LONG height,DWORD phase,BOOL shaderInput)
{
 TDrawDisplayFrame frame={sizeof(frame),TDRAW_OWNED_DISPLAY_ABI,TDRAW_DISPLAY_OPENGL,phase,dc,x,y,width,height,shaderInput};int action=TDRAW_DISPLAY_PASSTHROUGH;
 AcquireSRWLockShared(&callback_lock);if(callbacks.before)action=callbacks.before(callbacks.owner,&frame);ReleaseSRWLockShared(&callback_lock);
 if(action!=TDRAW_DISPLAY_RENDERED && action!=TDRAW_DISPLAY_RETAIN && action!=TDRAW_DISPLAY_PASSTHROUGH)action=TDRAW_DISPLAY_RETAIN;
 if(action==TDRAW_DISPLAY_RENDERED)InterlockedIncrement(phase==TDRAW_DISPLAY_BEFORE_BASE?&early_rendered:&late_rendered);
 else if(action==TDRAW_DISPLAY_RETAIN)InterlockedIncrement(&retained);
 return action;
}
void TDrawDisplayAfter(BOOL success)
{
 if(success)InterlockedIncrement(&swaps);
 AcquireSRWLockShared(&callback_lock);if(callbacks.after)callbacks.after(callbacks.owner,success);ReleaseSRWLockShared(&callback_lock);
}
void TDrawDisplayCountSurface(void){InterlockedIncrement(&surface_uploads);}
void TDrawDisplayCountPalette(void){InterlockedIncrement(&palette_uploads);}
void TDrawDisplayCountStockDraw(void){InterlockedIncrement(&stock_draws);InterlockedIncrement(&stock_frames);}
