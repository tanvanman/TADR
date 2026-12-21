#pragma once
#include <windows.h>
#ifdef __cplusplus
extern "C" {
#endif
#define TDRAW_OWNED_DISPLAY_ABI 2u
#define TDRAW_DISPLAY_OPENGL 1u
#define TDRAW_DISPLAY_BEFORE_BASE 1u
#define TDRAW_DISPLAY_BEFORE_SWAP 2u
#define TDRAW_DISPLAY_PASSTHROUGH 0
#define TDRAW_DISPLAY_RENDERED 1
#define TDRAW_DISPLAY_RETAIN 2
// Versioned presentation seam, not a Vulkan command interface. A Vulkan model
// backend must explicitly implement its own rendering and capability contract.
typedef struct TDrawDisplayFrame {
 DWORD size,abi,api,phase;HDC dc;LONG x,y,width,height;
 BOOL shaderInput;
} TDrawDisplayFrame;
typedef struct TDrawDisplayCallbacks {
 DWORD size,abi;void* owner;
 int (WINAPI *before)(void*,const TDrawDisplayFrame*);
 void (WINAPI *after)(void*,BOOL);
} TDrawDisplayCallbacks;
typedef struct TDrawDisplayStatistics {
 DWORD size,abi;ULONG earlyRendered,lateRendered,retained,stockFrames;
 ULONG surfaceUploads,paletteUploads,stockDraws,swaps;
} TDrawDisplayStatistics;
typedef BOOL (WINAPI *TDrawDisplayConnect)(const TDrawDisplayCallbacks*);
typedef BOOL (WINAPI *TDrawDisplayGetStatistics)(TDrawDisplayStatistics*);
BOOL WINAPI TDrawOwnedBackendConnect(const TDrawDisplayCallbacks* next);
BOOL WINAPI TDrawOwnedBackendGetStatistics(TDrawDisplayStatistics* out);
#ifdef __cplusplus
}
#endif
