#include "config.h"

#if TDF_GUARD_ENABLE

#include "TdfGuard.h"

#include <cstdio>
#include <new>

#include "SitePatches.h"
#include "TdfParse.h"
#include "iddrawsurface.h"

namespace
{
	// What the replacement relies on without replacing it: who builds, walks and frees the tree, and with
	// which allocator. The same in the stock exe and in the Escalation, ProTA, TA Zero, Twilight, Total
	// Mayhem, gammata and TAF builds.
	const StockRange kRelied[] = {
		{ 0x004C3E40u, 0x45Bu, 0x0C9B3B1Eu, "the parser" },
		{ 0x004C4340u, 0x0A8u, 0x36D381E1u, "the parser's trim" },
		{ 0x004C2F60u, 0x1B2u, 0x84059153u, "the parser's caller for a file" },
		{ 0x004C3120u, 0x120u, 0x99FE8FB2u, "the parser's caller for a text in memory" },
		{ 0x004C32F0u, 0x0A9u, 0x38BFE167u, "a section's destructor" },
		{ 0x004C42A0u, 0x09Fu, 0x3B127195u, "a section's contents' destructor" },
		{ 0x004C9180u, 0x016u, 0x11CD3ABBu, "the shared empty string" },
		{ 0x004C91A0u, 0x085u, 0xCC446D40u, "the counted strings" },
		{ 0x004C9390u, 0x01Fu, 0x285BEB87u, "the counted strings' release" },
		{ 0x004B4F10u, 0x00Eu, 0x6E03FDC9u, "operator new" },
		{ 0x004B4F20u, 0x00Eu, 0x6E03FDC9u, "operator delete" },
		{ 0x004B6BA0u, 0x081u, 0x30398B73u, "a section's checksum" },
		{ 0x004D83C0u, 0x08Bu, 0x04BA9F67u, "the allocator" },
		{ 0x004D85A0u, 0x00Eu, 0xC5E51C52u, "the allocator's free" },
		{ 0x004D8610u, 0x04Cu, 0x29A0344Fu, "a section's name" },
		{ 0x004E8890u, 0x014u, 0x851BD118u, "malloc" },
		{ 0x004E8820u, 0x068u, 0x9317AFA4u, "free" },
		{ 0x004F8A70u, 0x053u, 0x2EB22BEDu, "_stricmp" },
	};

	typedef void* (__cdecl *AllocFn)(size_t bytes);
	typedef void (__cdecl *FreeFn)(void* block);
	typedef void (__stdcall *FatalFn)(const char* text);   // a message box, then exit(1)
	const AllocFn EngineNew = reinterpret_cast<AllocFn>(0x004D83C0u);
	const AllocFn EngineMalloc = reinterpret_cast<AllocFn>(0x004E8890u);
	const FreeFn EngineFree = reinterpret_cast<FreeFn>(0x004E8820u);
	const FatalFn EngineFatal = reinterpret_cast<FatalFn>(0x004B6290u);

	const TdfParse::Memory kMemory = { EngineNew, EngineMalloc, EngineFree, reinterpret_cast<char*>(0x0050A77Cu) };

	SitePatches g_patches;

	// How many sections the engine's parser could have open at once: what its thread's stack holds. The
	// game's threads all have the size the exe asks for, 1 MB in every build.
	size_t Depth()
	{
		const BYTE* const exe = reinterpret_cast<const BYTE*>(GetModuleHandleA(NULL));
		const IMAGE_NT_HEADERS* const nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(
			exe + reinterpret_cast<const IMAGE_DOS_HEADER*>(exe)->e_lfanew);
		return nt->OptionalHeader.SizeOfStackReserve / TdfParse::kStackPerLevel;
	}

	__declspec(noreturn) void Refuse(const char* why, const char* section, const char* file)
	{
		char text[1024];   // the name comes first and may be of any length: it is cut to leave room for the file
		_snprintf_s(text, sizeof(text), _TRUNCATE, "Parse error in .TDF File! %s - name = '%.200s' from file %.500s",
			why, section, file ? file : "");
		IDDrawSurface::OutptFmtTxt("[TdfGuard] %s", text);
		EngineFatal(text);
		ExitProcess(1);   // EngineFatal does not return
	}

	// Set while ReadFile() reads, for its thread only: where an error goes in place of Refuse().
	std::string* g_why;
	DWORD g_whyThread;

	// The engine's constructor: __thiscall, 4 arguments. `end`, where a section's text ended, is only for
	// the parser's calls of itself; both of its other callers pass 0 (0x4C30C7, 0x4C3218).
	TdfParse::Section* __fastcall Parse(TdfParse::Section* self, int, const char* name, const char* text,
		const char** /*end*/, const char* file)
	{
		TdfParse::Result result;
		try
		{
			result = TdfParse::Parse(kMemory, self, name, text, Depth());
		}
		catch (const std::bad_alloc&)
		{
			result.error = TdfParse::kNoMemory;
			result.section = name;
		}
		if (result.error && g_why && g_whyThread == GetCurrentThreadId())
		{
			char text[256];
			_snprintf_s(text, sizeof(text), _TRUNCATE, "%s, in section '%.100s'", result.error, result.section);
			*g_why = text;
		}
		else if (result.error)
			Refuse(result.error, result.section, file);
		return self;
	}
}

namespace TdfGuard
{
	void Install()
	{
		if (!g_patches.Ready("[TdfGuard]", kRelied, "a damaged or malicious text file"))
			return;
		g_patches.Jump(0x004C3E40u, &Parse);
		if (!g_patches.Placed("[TdfGuard]"))
			return;
		IDDrawSurface::OutptFmtTxt("[TdfGuard] installed: TDF, FBI, OTA and GUI files are read by TADR's parser (0x4C3E40)");
	}

	void Shutdown() { g_patches.Remove(); }

	bool Installed() { return g_patches.Any(); }

	bool ReadFile(void* tdf, const char* path, std::string& why)
	{
		typedef int (__thiscall *ReadFn)(void* tdf, const char* path);
		why.clear();
		g_whyThread = GetCurrentThreadId();
		g_why = &why;
		const int read = reinterpret_cast<ReadFn>(0x004C2F60u)(tdf, path);
		g_why = nullptr;
		return read && why.empty();
	}
}

#endif
