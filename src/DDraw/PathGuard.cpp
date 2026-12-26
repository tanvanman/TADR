#include "config.h"

#if TDF_GUARD_ENABLE

#include "PathGuard.h"

#include <cstring>
#include <io.h>
#include <string>

#include "SitePatches.h"
#include "iddrawsurface.h"
#include "tafunctions.h"
#include "tamem.h"
#include "taHPI.h"

namespace
{
	const DWORD VA_MAKE_PATH = 0x004290F0u;

	const StockRange kRelied[] = {
		{ 0x004290F0u, 0x192u, 0x517918CDu, "the maker of a file's path" },
		{ 0x004BB0F0u, 0x02Au, 0x0DB79352u, "the cut of a name's extension" },
		{ 0x004BC4B0u, 0x350u, 0xA35AE016u, "the search for files" },
	};

	typedef POPENTAFILE (__stdcall *OpenFn)(const char* path);
	const OpenFn EngineOpen = reinterpret_cast<OpenFn>(0x004BB5B0u);

	SitePatches g_patches;

	// dir\name, its extension replaced when there is one to put: the cut is at the last dot (0x4BB0F0).
	std::string Make(const char* dir, const char* language, const char* name, const char* ext)
	{
		std::string path = dir;
		if (language)
			path += std::string("-") + language;
		path += std::string("\\") + name;
		if (!ext || !*ext)
			return path;
		const size_t dot = path.rfind('.');
		if (dot != std::string::npos)
			path.resize(dot);
		return path + "." + ext;
	}

	char* __stdcall MakePath(char* out, const char* dir, const char* name, const char* ext)
	{
		if (!PathGuard::Find(*reinterpret_cast<char (*)[PathGuard::kPath]>(out), dir, name, ext))
			IDDrawSurface::OutptFmtTxt("[PathGuard] a file name of %u characters is too long to open: %.200s",
				static_cast<unsigned>(std::strlen(name)), out);
		return out;
	}

	// Every search for files, in the archives or out of them, starts by copying what it looks for twice into a
	// block, 0x100 bytes for each. None is that long, so one that is finds nothing. The engine itself looks
	// into every folder of every archive at startup (0x4BE400). For 0x4BC4B0.
	const DWORD g_findFirst = 0x004BC4B9u;
	bool __stdcall FitsSearch(const char* pattern) { return strnlen(pattern, PathGuard::kPath) < PathGuard::kPath; }
	__declspec(naked) void FindFirstStub()
	{
		__asm
		{
			push  dword ptr [esp + 4]
			call  FitsSearch
			test  al, al
			jz    none
			push  ebx
			push  ebp
			push  esi
			push  edi
			push  0x20D
			jmp   dword ptr [g_findFirst]
		none:
			or    eax, -1
			ret   0x10
		}
	}

	// What a search finds, its user joins to the folder searched in 0x100 bytes of its own, and for a folder,
	// "\*" too, to search in it. A file or a folder that does not fit there is passed over, as one that is
	// not there: no file could be opened by its path. The finder's block starts with that folder, to its
	// last '\', or with the whole of a pattern that has none.
	bool __stdcall Fits(const char* folder, const char* name, bool isFolder)
	{
		const char* const end = std::strrchr(folder, '\\');
		return (end ? end + 1 - folder : 0) + std::strlen(name) + (isFolder ? 2 : 0) < PathGuard::kPath;
	}

	// For 0x4BC7CA, a file found in an archive: edi its entry, esi the finder's block, eax what is found.
	const DWORD g_found = 0x004BC7CFu, g_nextEntry = 0x004BC73Bu;
	__declspec(naked) void FoundStub()
	{
		__asm
		{
			push  eax
			movzx ecx, byte ptr [edi + 8]
			and   ecx, 1
			push  ecx
			push  dword ptr [edi]
			push  esi
			call  Fits
			test  al, al
			pop   eax
			jz    next
			mov   edi, [edi]
			lea   edx, [eax + 0x14]
			jmp   dword ptr [g_found]
		next:
			jmp   dword ptr [g_nextEntry]
		}
	}

	// And on the disk, by the C library's finder.
	typedef long (__cdecl *DiskFirstFn)(const char* pattern, _finddata32_t* found);
	typedef int (__cdecl *DiskNextFn)(long search, _finddata32_t* found);
	typedef int (__cdecl *DiskCloseFn)(long search);
	const DiskFirstFn EngineDiskFirst = reinterpret_cast<DiskFirstFn>(0x004E7DD0u);
	const DiskNextFn EngineDiskNext = reinterpret_cast<DiskNextFn>(0x004E7F00u);
	const DiskCloseFn EngineDiskClose = reinterpret_cast<DiskCloseFn>(0x004E8020u);

	bool FitsFound(const char* folder, const _finddata32_t& found) { return Fits(folder, found.name, (found.attrib & _A_SUBDIR) != 0); }
	int __stdcall DiskNext(long search, _finddata32_t* found, const char* folder)
	{
		int result;
		do result = EngineDiskNext(search, found);
		while (result != -1 && !FitsFound(folder, *found));
		return result;
	}
	long __stdcall DiskFirst(const char* pattern, _finddata32_t* found, const char* folder)
	{
		const long search = EngineDiskFirst(pattern, found);
		if (search == -1 || FitsFound(folder, *found) || DiskNext(search, found, folder) != -1)
			return search;
		EngineDiskClose(search);
		return -1;
	}
	__declspec(naked) void DiskFirstStub()     // for 0x4BC5D3: ebp the finder's block
	{
		__asm
		{
			push  ebp
			push  dword ptr [esp + 12]
			push  dword ptr [esp + 12]
			call  DiskFirst
			ret
		}
	}
	__declspec(naked) void DiskNextStub()      // for 0x4BC66F: esi the block
	{
		__asm
		{
			push  esi
			push  dword ptr [esp + 12]
			push  dword ptr [esp + 12]
			call  DiskNext
			ret
		}
	}
}

namespace PathGuard
{
	bool Find(char (&out)[kPath], const char* dir, const char* name, const char* ext)
	{
		std::string path;
		if (const char* const language = TA_Language())
		{
			path = Make(dir, language, name, ext);
			if (path.size() < kPath)
				if (const POPENTAFILE file = EngineOpen(path.c_str()))
				{
					fclose_HPI(file);
					std::memcpy(out, path.c_str(), path.size() + 1);
					return true;
				}
		}
		path = Make(dir, nullptr, name, ext);
		const bool fits = path.size() < kPath;
		if (!fits)
			path = path.substr(0, 200) + "...";
		std::memcpy(out, path.c_str(), path.size() + 1);
		return fits;
	}

	void Install()
	{
		if (!g_patches.Ready("[PathGuard]", kRelied, "a file name that is too long"))
			return;
		g_patches.Jump(VA_MAKE_PATH, &MakePath);
		g_patches.Jump(0x004BC4B0u, &FindFirstStub);
		g_patches.Jump(0x004BC7CAu, &FoundStub);
		g_patches.Call(0x004BC5D3u, &DiskFirstStub);
		g_patches.Call(0x004BC66Fu, &DiskNextStub);
		if (!g_patches.Placed("[PathGuard]"))
			return;
		IDDrawSurface::OutptFmtTxt("[PathGuard] installed: no file's name is too long for its path (0x4290F0, 0x4BC4B0, 0x4BC5D3, 0x4BC66F, 0x4BC7CA)");
	}

	void Shutdown() { g_patches.Remove(); }
}

#endif
