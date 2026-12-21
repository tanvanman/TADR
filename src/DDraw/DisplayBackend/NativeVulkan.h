#pragma once
#include <windows.h>

#ifdef __cplusplus
extern "C" {
#endif
enum { TDRAW_VK_STOCK = 0, TDRAW_VK_PRESENTED = 1, TDRAW_VK_RETRY = 2, TDRAW_VK_FAILED = -1 };
// An odd stamp means that the engine has not finished publishing its flip.
LONG __cdecl TDrawNativeVulkanCommitStamp(void);
void* __cdecl TDrawNativeVulkanOpen(HWND window,BOOL vsync);
int __cdecl TDrawNativeVulkanWorld(void* renderer,const RECT* viewport,unsigned width,unsigned height);
int __cdecl TDrawNativeVulkanStock(void* renderer,const RECT* viewport,const BYTE* pixels,const DWORD* palette,unsigned width,unsigned height,LONG stamp);
void __cdecl TDrawNativeVulkanClose(void* renderer);
#ifdef __cplusplus
}
#endif
