#include "NativeApiBindings.h"
#include "cnc-ddraw/inc/hook.h"
#include "cnc-ddraw/inc/winapi_hooks.h"
#include <string.h>
#include <stdlib.h>

// Ask the loader for GetProcAddress. Calling our GetProcAddress import here is
// unsafe: a loader shim can have redirected that very slot before this DLL's
// DllMain starts. Do not read kernel32's export table by hand instead: injected
// code does that, and endpoint security agents put traps on it (TADR issue #135).
typedef struct { USHORT Length; USHORT MaximumLength; PCHAR Buffer; } NativeAnsiString;
__declspec(dllimport) LONG NTAPI LdrGetProcedureAddress(PVOID module, NativeAnsiString* name, ULONG ordinal, PVOID* address);
#pragma comment(lib, "ntdll.lib")

static FARPROC NativeGetProcAddress(void)
{
    static char name[] = "GetProcAddress";
    NativeAnsiString text = {sizeof(name) - 1, sizeof(name), name};
    PVOID address = NULL;
    HMODULE kernel = GetModuleHandleA("kernel32.dll");
    if (!kernel || LdrGetProcedureAddress(kernel, &text, 0, &address) < 0) return NULL;
    return (FARPROC)address;
}

BOOL TDrawDisplayBindNativeApis(void)
{
    static BOOL bound;
    if (bound) return TRUE;

    // A C static initializer such as real_GetProcAddress = GetProcAddress stores
    // the linker import thunk, not the OS entry point. Its target changes if a
    // loader/compatibility layer rewrites this combined DLL's import table.
    // Resolve once, before hook_init, so real_* cannot route back into fake_*.
    TDrawStartupLog("resolving GetProcAddress", NULL);
    GETPROCADDRESSPROC resolve = (GETPROCADDRESSPROC)NativeGetProcAddress();
    TDrawStartupLog("GetProcAddress", (const void*)resolve);
    if (!resolve || resolve == fake_GetProcAddress) return FALSE;
    real_GetProcAddress = resolve;

    for (unsigned i = 0; g_hook_hooklist[i].module_name[0]; ++i)
    {
        HMODULE module = GetModuleHandleA(g_hook_hooklist[i].module_name);
        if (!module) continue; // optional APIs are resolved when their module loads
        for (unsigned n = 0; g_hook_hooklist[i].data[n].function_name[0]; ++n)
        {
            PROC* saved = g_hook_hooklist[i].data[n].function;
            if (!saved) continue;
            PROC target = resolve(module, g_hook_hooklist[i].data[n].function_name);
            if (target) *saved = target;
        }
    }
    bound = TRUE;
    return TRUE;
}
