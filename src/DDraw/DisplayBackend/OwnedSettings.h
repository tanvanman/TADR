#pragma once
#include <windows.h>
#ifdef __cplusplus
extern "C" {
#endif
#define TDRAW_DISPLAY_SETTINGS_ABI 6u
#define TDRAW_BACKEND_OPENGL 0
#define TDRAW_BACKEND_VULKAN 1
#define TDRAW_VULKAN_RUNTIME_MISSING 1
#define TDRAW_VULKAN_RUNTIME_INVALID 2
#define TDRAW_VULKAN_DEVICE_FAILED 3
#define TDRAW_VULKAN_OUTPUT_FAILED 4
#define TDRAW_SHADER_DEFAULT 0
#define TDRAW_SHADER_CATMULL_ROM 0
#define TDRAW_SHADER_NEAREST 1
#define TDRAW_SHADER_SHARP_BILINEAR 2
#define TDRAW_SHADER_LANCZOS2 3
#define TDRAW_SHADER_JINC2_DEDITHER 4
#define TDRAW_SHADER_BILINEAR 5
#define TDRAW_SHADER_COUNT 6
typedef struct TDrawDisplaySettings {
 DWORD size,abi;int mode,scaling,maxfps,width,height;BOOL vsync,border;
 int shaderMode;
 char shaderPath[MAX_PATH];
 int graphicsBackend;
 BOOL lockCursor,adjMouse;
 int posX,posY;
} TDrawDisplaySettings;
typedef struct TDrawDisplaySettingsStatus {DWORD size,abi,pending,lastError,applied,shaderResult;BOOL backendRestartRequired;DWORD backendFallback;int activeBackend;} TDrawDisplaySettingsStatus;
void __cdecl TDrawDisplaySettingsInitialize(const char* iniPath);
BOOL WINAPI TDrawOwnedDisplayGetSettings(TDrawDisplaySettings* settings,TDrawDisplaySettingsStatus* status);
BOOL WINAPI TDrawOwnedDisplayRequestSettings(const TDrawDisplaySettings* settings);
BOOL __cdecl TDrawDisplaySettingsMessage(HWND window,UINT message);
void __cdecl TDrawDisplaySettingsCommit(void);
void __cdecl TDrawDisplaySettingsSessionEnded(void);
void __cdecl TDrawDisplaySettingsShaderResult(BOOL loaded);
void __cdecl TDrawDisplaySaveWindowPosition(void);
int __cdecl TDrawDisplayStartupBackend(void);
void __cdecl TDrawDisplayBackendFallback(DWORD reason);
int __cdecl TDrawDisplayScaleFilter(void);
void __cdecl TDrawDisplayUpdatePalette(const DWORD* bgr256);
BOOL __cdecl TDrawDisplayCopyPalette(DWORD* out256);
BOOL __cdecl TDrawDisplaySetHardwareCursor(unsigned long long serial,const BYTE* pixels,unsigned width,unsigned height,BYTE key,int hotX,int hotY);
void __cdecl TDrawDisplayClearHardwareCursor(void);
void __cdecl TDrawDisplayRequestHardwareCursorClear(LONG expectedGen);
LONG __cdecl TDrawDisplayHardwareCursorGen(void);
HCURSOR __cdecl TDrawDisplayGetHardwareCursor(void);
const volatile LONG* __cdecl TDrawDisplayHardwareCursorFlag(void);
#ifdef __cplusplus
}
#endif
