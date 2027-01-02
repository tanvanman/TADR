#define NOMINMAX
#include "../config.h"
#include "OwnedBackend.h"
#if HARDWARE_RENDERER_ENABLE
#include <ddraw.h>
#include <cstring>
#include "OwnedSettings.h"
#include "NativeApiBindings.h"
#include "../iddrawsurface.h"
#include <cstdio>
extern "C" {
extern HMODULE g_oglu_hmodule;
BOOL WINAPI TDrawCnc_DllMain(HANDLE,DWORD,LPVOID);
extern BOOL GameHandlesClose;
HRESULT WINAPI TDrawCnc_DirectDrawCreate(GUID*,LPDIRECTDRAW*,IUnknown*);
HRESULT WINAPI TDrawCnc_DirectDrawCreateClipper(DWORD,LPDIRECTDRAWCLIPPER*,IUnknown*);
HRESULT WINAPI TDrawCnc_DirectDrawCreateEx(GUID*,LPVOID*,REFIID,IUnknown*);
HRESULT WINAPI TDrawCnc_DirectDrawEnumerateA(LPDDENUMCALLBACKA,LPVOID);
HRESULT WINAPI TDrawCnc_DirectDrawEnumerateW(LPDDENUMCALLBACKW,LPVOID);
HRESULT WINAPI TDrawCnc_DirectDrawEnumerateExA(LPDDENUMCALLBACKEXA,LPVOID,DWORD);
HRESULT WINAPI TDrawCnc_DirectDrawEnumerateExW(LPDDENUMCALLBACKEXW,LPVOID,DWORD);
DWORD WINAPI TDrawCnc_AcquireDDThreadLock(void);
DWORD WINAPI TDrawCnc_ReleaseDDThreadLock(void);
DWORD WINAPI TDrawCnc_CompleteCreateSysmemSurface(DWORD);
HRESULT WINAPI TDrawCnc_D3DParseUnknownCommand(LPVOID,LPVOID*);
DWORD WINAPI TDrawCnc_DDInternalLock(DWORD,DWORD);
DWORD WINAPI TDrawCnc_DDInternalUnlock(DWORD);
}
extern "C" void __cdecl TDrawStartupLog(const char* step,const void* address)
{
 char line[400];char path[MAX_PATH]="?";HMODULE module=nullptr;
 if(!address){sprintf_s(line,"[OwnedBackend] %s",step);IDDrawSurface::OutptTxt(line);return;}
 if(GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,static_cast<LPCSTR>(address),&module))GetModuleFileNameA(module,path,MAX_PATH);
 const char* base=strrchr(path,'\\');
 sprintf_s(line,"[OwnedBackend] %s = %p in %s",step,address,base?base+1:path);IDDrawSurface::OutptTxt(line);
}
namespace OwnedBackend {
static HMODULE owner=nullptr,native=nullptr;
bool Attach(HMODULE module){if(owner)return owner==module;if(!TDrawCnc_DllMain(module,DLL_PROCESS_ATTACH,nullptr))return false;owner=module;return true;}
void ConfigureDisplay(const char* path){TDrawDisplaySettingsInitialize(path);}
HMODULE ModelGlProvider(){return g_oglu_hmodule;}
void ThreadEvent(DWORD reason){if(owner && (reason==DLL_THREAD_ATTACH || reason==DLL_THREAD_DETACH))TDrawCnc_DllMain(owner,reason,nullptr);}
void Detach(){if(owner){TDrawCnc_DllMain(owner,DLL_PROCESS_DETACH,nullptr);owner=nullptr;}if(native){FreeLibrary(native);native=nullptr;}}
FARPROC Entry(const char* name)
{
 if(!name)return nullptr;
 if(!strcmp(name,"GameHandlesClose"))return reinterpret_cast<FARPROC>(&GameHandlesClose);
#define ENTRY(n) if(!strcmp(name,#n))return reinterpret_cast<FARPROC>(&TDrawCnc_##n)
 ENTRY(DirectDrawCreate);ENTRY(DirectDrawCreateClipper);ENTRY(DirectDrawCreateEx);
 ENTRY(DirectDrawEnumerateA);ENTRY(DirectDrawEnumerateW);ENTRY(DirectDrawEnumerateExA);ENTRY(DirectDrawEnumerateExW);
 ENTRY(AcquireDDThreadLock);ENTRY(ReleaseDDThreadLock);ENTRY(CompleteCreateSysmemSurface);
 ENTRY(D3DParseUnknownCommand);ENTRY(DDInternalLock);ENTRY(DDInternalUnlock);
#undef ENTRY
 // Only the OS implementation may satisfy an undocumented legacy export. Do
 // not discover/load a second local wrapper behind the owned compatibility core.
 if(!native){char path[MAX_PATH]={};UINT n=GetSystemDirectoryA(path,MAX_PATH);if(!n || n+11>=MAX_PATH)return nullptr;strcat_s(path,"\\ddraw.dll");native=LoadLibraryA(path);}
 return native?GetProcAddress(native,name):nullptr;
}
}
#else
namespace OwnedBackend {void ConfigureDisplay(const char*){}bool Attach(HMODULE){return false;}void Detach(){}void ThreadEvent(DWORD){}FARPROC Entry(const char*){return nullptr;}}
#endif
