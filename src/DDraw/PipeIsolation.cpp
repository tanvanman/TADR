#include "PipeIsolation.h"

#ifdef TADR_DEBUG_PIPE

#include "iddrawsurface.h"

#include <windows.h>
#include <psapi.h>
#include <intrin.h>
#include <string.h>
#include <wchar.h>

#pragma intrinsic(_ReturnAddress)

namespace
{
const UINT EXIT_ISOLATION_FAILED = 3;

// A variable tadr-cli set that this process cannot honour ends it: an instance that ran on with the
// player's registry or with the session's shared names would corrupt the very things the
// variable exists to keep apart.
void Fail(const char* what)
{
	IDDrawSurface::OutptFmtTxt("[DebugPipe] %s: the game ends", what);
	TerminateProcess(GetCurrentProcess(), EXIT_ISOLATION_FAILED);
}

// ------------------------------------------------------------------------------------ registry
//
// TADR_REGISTRY_HIVE names the instance's hive file. RegLoadAppKey mounts it nowhere in the
// registry and takes it exclusively (a second game on one file fails here); RegOverridePredefKey
// makes it this process's HKEY_CURRENT_USER for every key opened afterwards: TA's in WinMain,
// TADRConfig's after this in DllMain, the Patch Loader's. The handle stays open for the process's
// life, and Windows unloads the hive when the process ends.
void IsolateRegistry()
{
	char path[MAX_PATH];
	DWORD n = GetEnvironmentVariableA("TADR_REGISTRY_HIVE", path, sizeof path);
	if (n == 0)
		return;
	if (n >= sizeof path)
	{
		Fail("registry: TADR_REGISTRY_HIVE is longer than MAX_PATH");
		return;
	}
	HKEY hive = NULL;
	LONG rc = RegLoadAppKeyA(path, &hive, KEY_ALL_ACCESS, 0, 0);
	if (rc == ERROR_SUCCESS)
		rc = RegOverridePredefKey(HKEY_CURRENT_USER, hive);
	if (rc != ERROR_SUCCESS)
	{
		char msg[MAX_PATH + 96];
		wsprintfA(msg, "registry: HKEY_CURRENT_USER could not be %s (error %ld)", path, rc);
		Fail(msg);
		return;
	}
	IDDrawSurface::OutptFmtTxt("[DebugPipe] registry: HKEY_CURRENT_USER is %s", path);
}

// ------------------------------------------------------------------------------- named objects
//
// TADR_NAME_SUFFIX is appended to the name of every file mapping, semaphore, mutex and event that
// code of a module in the game's folder (TotalA.exe's folder: TA, TADR, the recorder, a mod's DLLs)
// creates or opens. Within one game every module asks for the same suffixed name, so its own
// sharing (TADR and the recorder on TADemo-MKChat, ...) holds; across games the names differ, so
// TA's single-instance semaphore ("Total Annihilation", 0x49E885) and TADR's blocks no longer
// meet. Windows' own DLLs keep their names: what they share with other processes (DirectPlay's
// service, ...) stays shared. A name the game's folder shares with a process outside it is
// suffixed all the same: TADR's read of a DirectPlay lobby's connect data
// (DPLobby-ConnectDataSharedMemory-<pid>) finds none, so a lobby launch does not reach a tadr-cli
// instance. The caller is the hooked function's return address, the code that called the API:
// the hooks are reached by jumps only.
//
// A hook never takes the loader lock. Any thread can enter one, including a thread that a DllMain
// -- run under that lock -- waits for, so a hook that took it (GetModuleHandleEx and
// GetModuleFileName do) could deadlock the process. The caller's file comes instead from
// VirtualQuery (its image's base) and GetMappedFileName (that image's file, as an NT device path):
// each one NtQueryVirtualMemory call.
//
// The rename is idempotent (a name already ending in the suffix is kept), so a call that passes
// through two hooked layers -- a kernel32 entry that jumps into kernelbase's -- is suffixed once.
//
// The hooks must be in place before the game's folder names anything: AtProcessAttach is first in
// TADR's DllMain. MEASURED under Wine (relay of every Create/Open of the four kinds from process
// start, ProTA 4.8): the first name from the game's folder is TADR's own TADemo-MKChat, after
// tdraw.dll loads; cnc-ddraw and the Patch Loader name nothing, and TA's semaphore comes in WinMain.
// MEASURED on Windows 10 (ProTA 4.8, two instances at once): tdraw's blocks, TAFGameState and the
// lobby's connect data, then TotalA.exe's semaphore, each carry their instance's suffix; Windows'
// own unnamed and named objects (dsound's DllMain mutex, ...) pass unchanged.
//
// Each entry point is hooked at its hot-patch site: a function compiled for it starts with
// `mov edi, edi` after five bytes of padding, so a long jump goes into the padding and a two-byte
// short jump over the `mov`, written in one store; the original stays callable at +2. An entry
// that is not such a function ends the game rather than leave a kind of name unsuffixed.
// Windows' kernelbase is built for hot patching and kernel32's entries are jumps into it. Wine's
// kernel32 CreateFileMappingA and OpenFileMappingA start `push ebp` (DISASSEMBLED, Wine 9.0
// i386-windows), so under Wine the variable ends the game; tadr-cli sets it on Windows only, as each
// Wine prefix has a wineserver, and so a namespace, of its own.

wchar_t s_gameDir[MAX_PATH];
size_t s_gameDirLen;
char s_suffixA[64];
wchar_t s_suffixW[64];
size_t s_suffixLen;

// The NT path of the image file mapped at `address`; 0 when it is not an image.
DWORD ImageFile(const void* address, wchar_t* path)
{
	MEMORY_BASIC_INFORMATION mbi;
	if (!VirtualQuery(address, &mbi, sizeof mbi) || mbi.Type != MEM_IMAGE)
		return 0;
	return GetMappedFileNameW(GetCurrentProcess(), mbi.AllocationBase, path, MAX_PATH);
}

bool FromGameFolder(void* ret, char* module, size_t moduleSize)
{
	wchar_t path[MAX_PATH];
	DWORD n = ImageFile(ret, path);
	if (n == 0 || n >= MAX_PATH || n <= s_gameDirLen || _wcsnicmp(path, s_gameDir, s_gameDirLen) != 0)
		return false;
	WideCharToMultiByte(CP_ACP, 0, path + s_gameDirLen, -1, module, (int)moduleSize, NULL, NULL);
	return true;
}

size_t Length(const char* s) { return strlen(s); }
size_t Length(const wchar_t* s) { return wcslen(s); }
const char* Suffix(const char*) { return s_suffixA; }
const wchar_t* Suffix(const wchar_t*) { return s_suffixW; }

void LogRename(const char* name, const char* module)
{
	IDDrawSurface::OutptFmtTxt("[DebugPipe] names: %s%s (%s)", name, s_suffixA, module);
}

void LogRename(const wchar_t* name, const char* module)
{
	char a[MAX_PATH];
	WideCharToMultiByte(CP_ACP, 0, name, -1, a, sizeof a, NULL, NULL);
	LogRename(a, module);
}

// The name to pass on, in `name`: unchanged, or the name and the suffix in `buf` (MAX_PATH
// characters). An unnamed object (NULL or "") passes unchanged: it is private to its handle.
// False only when the suffixed name would not fit: the call then fails rather than share a name.
template <class C>
bool Named(void* ret, const C*& name, C* buf)
{
	if (!name || !*name)
		return true;
	char module[MAX_PATH];
	if (!FromGameFolder(ret, module, sizeof module))
		return true;
	size_t len = Length(name);
	if (len >= s_suffixLen && memcmp(name + len - s_suffixLen, Suffix(name), s_suffixLen * sizeof(C)) == 0)
		return true;
	if (len + s_suffixLen >= MAX_PATH)
		return false;
	memcpy(buf, name, len * sizeof(C));
	memcpy(buf + len, Suffix(name), (s_suffixLen + 1) * sizeof(C));
	LogRename(name, module);
	name = buf;
	return true;
}

// One hook per entry point and layer (a kernel32 body and a kernelbase body are two layers);
// NAME is the parameter that carries the object's name.
#define NAMED_OBJECT_HOOK(API, CH, PARAMS, ARGS, NAME)                                  \
	typedef HANDLE(WINAPI* API##_t) PARAMS;                                               \
	API##_t o_##API[2];                                                                   \
	template <int LAYER> HANDLE WINAPI h_##API PARAMS                                     \
	{                                                                                     \
		CH buf[MAX_PATH];                                                                 \
		if (!Named(_ReturnAddress(), NAME, buf))                                          \
		{                                                                                 \
			SetLastError(ERROR_FILENAME_EXCED_RANGE);                                     \
			return NULL;                                                                  \
		}                                                                                 \
		return o_##API[LAYER] ARGS;                                                       \
	}

#define NAMED_OBJECT_HOOKS(KIND_A, KIND_W, PARAMS_A, PARAMS_W, ARGS, NAME) \
	NAMED_OBJECT_HOOK(KIND_A, char, PARAMS_A, ARGS, NAME)                  \
	NAMED_OBJECT_HOOK(KIND_W, wchar_t, PARAMS_W, ARGS, NAME)

NAMED_OBJECT_HOOKS(CreateFileMappingA, CreateFileMappingW,
	(HANDLE f, LPSECURITY_ATTRIBUTES sa, DWORD prot, DWORD hi, DWORD lo, LPCSTR name),
	(HANDLE f, LPSECURITY_ATTRIBUTES sa, DWORD prot, DWORD hi, DWORD lo, LPCWSTR name),
	(f, sa, prot, hi, lo, name), name)
NAMED_OBJECT_HOOKS(OpenFileMappingA, OpenFileMappingW,
	(DWORD access, BOOL inherit, LPCSTR name), (DWORD access, BOOL inherit, LPCWSTR name),
	(access, inherit, name), name)
NAMED_OBJECT_HOOKS(CreateSemaphoreA, CreateSemaphoreW,
	(LPSECURITY_ATTRIBUTES sa, LONG initial, LONG most, LPCSTR name),
	(LPSECURITY_ATTRIBUTES sa, LONG initial, LONG most, LPCWSTR name),
	(sa, initial, most, name), name)
NAMED_OBJECT_HOOKS(CreateSemaphoreExA, CreateSemaphoreExW,
	(LPSECURITY_ATTRIBUTES sa, LONG initial, LONG most, LPCSTR name, DWORD flags, DWORD access),
	(LPSECURITY_ATTRIBUTES sa, LONG initial, LONG most, LPCWSTR name, DWORD flags, DWORD access),
	(sa, initial, most, name, flags, access), name)
NAMED_OBJECT_HOOKS(OpenSemaphoreA, OpenSemaphoreW,
	(DWORD access, BOOL inherit, LPCSTR name), (DWORD access, BOOL inherit, LPCWSTR name),
	(access, inherit, name), name)
NAMED_OBJECT_HOOKS(CreateMutexA, CreateMutexW,
	(LPSECURITY_ATTRIBUTES sa, BOOL owner, LPCSTR name), (LPSECURITY_ATTRIBUTES sa, BOOL owner, LPCWSTR name),
	(sa, owner, name), name)
NAMED_OBJECT_HOOKS(CreateMutexExA, CreateMutexExW,
	(LPSECURITY_ATTRIBUTES sa, LPCSTR name, DWORD flags, DWORD access),
	(LPSECURITY_ATTRIBUTES sa, LPCWSTR name, DWORD flags, DWORD access),
	(sa, name, flags, access), name)
NAMED_OBJECT_HOOKS(OpenMutexA, OpenMutexW,
	(DWORD access, BOOL inherit, LPCSTR name), (DWORD access, BOOL inherit, LPCWSTR name),
	(access, inherit, name), name)
NAMED_OBJECT_HOOKS(CreateEventA, CreateEventW,
	(LPSECURITY_ATTRIBUTES sa, BOOL manual, BOOL initial, LPCSTR name),
	(LPSECURITY_ATTRIBUTES sa, BOOL manual, BOOL initial, LPCWSTR name),
	(sa, manual, initial, name), name)
NAMED_OBJECT_HOOKS(CreateEventExA, CreateEventExW,
	(LPSECURITY_ATTRIBUTES sa, LPCSTR name, DWORD flags, DWORD access),
	(LPSECURITY_ATTRIBUTES sa, LPCWSTR name, DWORD flags, DWORD access),
	(sa, name, flags, access), name)
NAMED_OBJECT_HOOKS(OpenEventA, OpenEventW,
	(DWORD access, BOOL inherit, LPCSTR name), (DWORD access, BOOL inherit, LPCWSTR name),
	(access, inherit, name), name)

struct EntryPoint
{
	const char* name;
	void* hook[2];
	void** original;
};

#define ENTRY(API) { #API, { (void*)&h_##API<0>, (void*)&h_##API<1> }, (void**)o_##API }

const EntryPoint s_entryPoints[] = {
	ENTRY(CreateFileMappingA), ENTRY(CreateFileMappingW), ENTRY(OpenFileMappingA), ENTRY(OpenFileMappingW),
	ENTRY(CreateSemaphoreA), ENTRY(CreateSemaphoreW), ENTRY(CreateSemaphoreExA), ENTRY(CreateSemaphoreExW),
	ENTRY(OpenSemaphoreA), ENTRY(OpenSemaphoreW),
	ENTRY(CreateMutexA), ENTRY(CreateMutexW), ENTRY(CreateMutexExA), ENTRY(CreateMutexExW),
	ENTRY(OpenMutexA), ENTRY(OpenMutexW),
	ENTRY(CreateEventA), ENTRY(CreateEventW), ENTRY(CreateEventExA), ENTRY(CreateEventExW),
	ENTRY(OpenEventA), ENTRY(OpenEventW),
};

const int MAX_FORWARDS = 8;

// The function an export runs: through import thunks (`jmp [ptr]`) and jumps (`jmp rel32`).
BYTE* Body(BYTE* p)
{
	for (int i = 0; p && i < MAX_FORWARDS; ++i)
	{
		if (p[0] == 0xFF && p[1] == 0x25)
			p = **(BYTE***)(p + 2);
		else if (p[0] == 0xE9)
			p += 5 + *(INT32*)(p + 1);
		else
			break;
	}
	return p;
}

bool HotPatchable(const BYTE* p)
{
	if (((UINT_PTR)p & 1) != 0 || p[0] != 0x8B || p[1] != 0xFF)
		return false;
	for (int i = 1; i <= 5; ++i)
		if (p[-i] != 0x90 && p[-i] != 0xCC)
			return false;
	return true;
}

bool HotPatch(BYTE* p, void* hook)
{
	DWORD old;
	if (!VirtualProtect(p - 5, 7, PAGE_EXECUTE_READWRITE, &old))
		return false;
	p[-5] = 0xE9;
	*(INT32*)(p - 4) = (INT32)((BYTE*)hook - p);
	InterlockedExchange16((SHORT*)p, (SHORT)0xF9EB);   // jmp short -7, onto the long jump
	VirtualProtect(p - 5, 7, old, &old);
	FlushInstructionCache(GetCurrentProcess(), p - 5, 7);
	return true;
}

void SuffixNamedObjects()
{
	DWORD n = GetEnvironmentVariableW(L"TADR_NAME_SUFFIX", s_suffixW, _countof(s_suffixW));
	if (n == 0)
		return;
	if (n >= _countof(s_suffixW))
	{
		Fail("names: TADR_NAME_SUFFIX is too long");
		return;
	}
	s_suffixLen = n;
	WideCharToMultiByte(CP_ACP, 0, s_suffixW, -1, s_suffixA, sizeof s_suffixA, NULL, NULL);
	if (strlen(s_suffixA) != s_suffixLen)
	{
		Fail("names: TADR_NAME_SUFFIX is not one byte a character in the ANSI code page");
		return;
	}

	DWORD len = ImageFile(GetModuleHandleW(NULL), s_gameDir);
	wchar_t* slash = len && len < MAX_PATH ? wcsrchr(s_gameDir, L'\\') : NULL;
	if (!slash)
	{
		Fail("names: the game's folder is unknown");
		return;
	}
	slash[1] = 0;
	s_gameDirLen = wcslen(s_gameDir);

	HMODULE layers[2] = { GetModuleHandleA("kernel32.dll"), GetModuleHandleA("kernelbase.dll") };
	BYTE* hooked[_countof(s_entryPoints) * 2];
	int hookedCount = 0;
	for (const EntryPoint& e : s_entryPoints)
	{
		int layer = 0;
		for (HMODULE m : layers)
		{
			FARPROC f = m ? GetProcAddress(m, e.name) : NULL;
			BYTE* body = f ? Body((BYTE*)f) : NULL;
			bool seen = false;
			for (int i = 0; i < hookedCount; ++i)
				seen = seen || hooked[i] == body;
			if (!body || seen)
				continue;
			char msg[160];
			if (!HotPatchable(body))
			{
				wsprintfA(msg, "names: %s at 0x%08X has no hot-patch site", e.name, (unsigned)(UINT_PTR)body);
				Fail(msg);
				return;
			}
			e.original[layer] = body + 2;
			if (!HotPatch(body, e.hook[layer]))
			{
				wsprintfA(msg, "names: %s at 0x%08X could not be written", e.name, (unsigned)(UINT_PTR)body);
				Fail(msg);
				return;
			}
			hooked[hookedCount++] = body;
			++layer;
		}
	}
	IDDrawSurface::OutptFmtTxt("[DebugPipe] names: what the game's folder names ends in %s (%d entry points)",
		s_suffixA, hookedCount);
}
}

namespace PipeIsolation
{
void AtProcessAttach()
{
	IsolateRegistry();
	SuffixNamedObjects();
}

void NameWindow(HWND wnd)
{
	char instance[64];
	DWORD n = GetEnvironmentVariableA("TADR_INSTANCE", instance, sizeof instance);
	if (!wnd || n == 0 || n >= sizeof instance)
		return;
	char prefix[80];
	wsprintfA(prefix, "%s - ", instance);
	char title[256];
	GetWindowTextA(wnd, title, sizeof title);
	if (strncmp(title, prefix, strlen(prefix)) == 0)
		return;
	char named[sizeof prefix + sizeof title];
	wsprintfA(named, "%s%s", prefix, title);
	SetWindowTextA(wnd, named);
}
}

#endif
