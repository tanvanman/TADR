#include "NativeApiBindings.h"
#include "cnc-ddraw/inc/hook.h"
#include "cnc-ddraw/inc/winapi_hooks.h"
#include <string.h>
#include <stdlib.h>

static BOOL NativeSpan(DWORD rva, SIZE_T bytes, DWORD imageSize)
{
    return rva < imageSize && bytes <= imageSize - rva;
}

// Bootstrap GetProcAddress from the already loaded system module's export
// directory. Calling our GetProcAddress import here is unsafe: a loader shim
// can have redirected that very slot before this DLL's DllMain starts.
// Forwarders are followed only through already loaded modules, with bounds and
// depth limits. This does not load another wrapper or modify any OS module.
static FARPROC NativeExport(HMODULE module, const char* name, unsigned depth)
{
    if (!module || !name || depth >= 8) return NULL;
    __try
    {
        BYTE* base = (BYTE*)module;
        IMAGE_DOS_HEADER* dos = (IMAGE_DOS_HEADER*)base;
        if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew < 0 || dos->e_lfanew > 1024 * 1024) return NULL;
        IMAGE_NT_HEADERS32* nt = (IMAGE_NT_HEADERS32*)(base + dos->e_lfanew);
        if (nt->Signature != IMAGE_NT_SIGNATURE || nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR32_MAGIC ||
            nt->OptionalHeader.NumberOfRvaAndSizes <= IMAGE_DIRECTORY_ENTRY_EXPORT) return NULL;
        DWORD size = nt->OptionalHeader.SizeOfImage;
        IMAGE_DATA_DIRECTORY dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
        if (dir.Size < sizeof(IMAGE_EXPORT_DIRECTORY) || !NativeSpan(dir.VirtualAddress, dir.Size, size)) return NULL;
        IMAGE_EXPORT_DIRECTORY* exports = (IMAGE_EXPORT_DIRECTORY*)(base + dir.VirtualAddress);
        if (!NativeSpan(exports->AddressOfFunctions, (SIZE_T)exports->NumberOfFunctions * sizeof(DWORD), size) ||
            exports->NumberOfFunctions > size / sizeof(DWORD) || exports->NumberOfNames > size / sizeof(DWORD) ||
            !NativeSpan(exports->AddressOfNames, (SIZE_T)exports->NumberOfNames * sizeof(DWORD), size) ||
            !NativeSpan(exports->AddressOfNameOrdinals, (SIZE_T)exports->NumberOfNames * sizeof(WORD), size)) return NULL;
        DWORD index = exports->NumberOfFunctions;
        if (name[0] == '#')
        {
            char* end;unsigned long ordinal = strtoul(name + 1, &end, 10);
            if (end == name + 1 || *end || ordinal < exports->Base) return NULL;
            index = ordinal - exports->Base;
        }
        else
        {
            DWORD* names = (DWORD*)(base + exports->AddressOfNames);
            WORD* ordinals = (WORD*)(base + exports->AddressOfNameOrdinals);
            size_t length = strlen(name);
            if (length > 127) return NULL;
            for (DWORD n = 0; n < exports->NumberOfNames; ++n)
                if (NativeSpan(names[n], length + 1, size) && !memcmp(base + names[n], name, length + 1)) {index = ordinals[n];break;}
        }
        if (index >= exports->NumberOfFunctions) return NULL;
        DWORD rva = ((DWORD*)(base + exports->AddressOfFunctions))[index];
        if (!rva || !NativeSpan(rva, 1, size)) return NULL;
        if (rva >= dir.VirtualAddress && rva - dir.VirtualAddress < dir.Size)
        {
            char forward[160];DWORD available = dir.Size - (rva - dir.VirtualAddress);size_t n = 0;
            while (n + 1 < sizeof(forward) && n < available && base[rva + n]) {forward[n] = (char)base[rva + n];++n;}
            if (n >= available || base[rva + n] || n + 1 >= sizeof(forward)) return NULL;
            forward[n] = 0;char* dot = strrchr(forward, '.');
            if (!dot || dot == forward || !dot[1]) return NULL;
            *dot = 0;char provider[160];strcpy_s(provider, sizeof(provider), forward);
            if (!strchr(provider, '.')) strcat_s(provider, sizeof(provider), ".dll");
            return NativeExport(GetModuleHandleA(provider), dot + 1, depth + 1);
        }
        return (FARPROC)(base + rva);
    }
    __except(EXCEPTION_EXECUTE_HANDLER) {return NULL;}
}


BOOL TDrawDisplayBindNativeApis(void)
{
    static BOOL bound;
    if (bound) return TRUE;

    // A C static initializer such as real_GetProcAddress = GetProcAddress stores
    // the linker import thunk, not the OS entry point. Its target changes if a
    // loader/compatibility layer rewrites this combined DLL's import table.
    // Resolve once, before hook_init, so real_* cannot route back into fake_*.
    HMODULE kernel = GetModuleHandleA("kernel32.dll");
    GETPROCADDRESSPROC resolve = (GETPROCADDRESSPROC)NativeExport(kernel, "GetProcAddress", 0);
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
