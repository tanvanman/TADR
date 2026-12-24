#pragma once

// TotalA.exe's code and data at their own address in a test's process, never started: what the tests that
// run the engine's own functions share. The test is 32-bit, linked away from 0x400000, with a stack too large
// to be put there (net_transport_exe_test.cpp has the command).

#include <windows.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace ExeImage
{
	const DWORD kBase = 0x400000, kSize = 0x12E000;

	// A jump to `with` in place of the function at `at`.
	inline void Replace(DWORD at, const void* with)
	{
		BYTE* const p = reinterpret_cast<BYTE*>(at);
		p[0] = 0xE9;
		*reinterpret_cast<LONG*>(p + 1) = reinterpret_cast<LONG>(with) - static_cast<LONG>(at + 5);
	}

	// The sections of the exe, in the process Child() made room in. Its imports are not filled in.
	inline bool Map(const char* path)
	{
		FILE* const f = std::fopen(path, "rb");
		if (!f)
			return false;
		std::vector<BYTE> file(1 << 21);
		file.resize(std::fread(file.data(), 1, file.size(), f));
		std::fclose(f);
		const IMAGE_NT_HEADERS32* const nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(&file[*reinterpret_cast<DWORD*>(&file[0x3C])]);
		if (!VirtualAlloc(reinterpret_cast<void*>(kBase), kSize, MEM_COMMIT, PAGE_EXECUTE_READWRITE))
			return false;
		const IMAGE_SECTION_HEADER* s = IMAGE_FIRST_SECTION(nt);
		for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++s)
			std::memcpy(reinterpret_cast<void*>(kBase + s->VirtualAddress), &file[s->PointerToRawData], min(s->SizeOfRawData, s->Misc.VirtualSize));
		return true;
	}

	// This process again, with the exe's address reserved before Windows can put a heap there, and `child`
	// after the exe's name. Its exit code.
	inline int Child(const char* exe)
	{
		char self[MAX_PATH];
		GetModuleFileNameA(nullptr, self, MAX_PATH);
		std::string line = "\"" + std::string(self) + "\" \"" + exe + "\" child";
		STARTUPINFOA start = { sizeof(start) };
		PROCESS_INFORMATION child;
		if (!CreateProcessA(self, &line[0], nullptr, nullptr, TRUE, CREATE_SUSPENDED, nullptr, nullptr, &start, &child))
			return 2;
		if (!VirtualAllocEx(child.hProcess, reinterpret_cast<void*>(kBase), kSize, MEM_RESERVE, PAGE_EXECUTE_READWRITE))
			std::puts("the exe's address is taken");
		ResumeThread(child.hThread);
		WaitForSingleObject(child.hProcess, INFINITE);
		DWORD code = 2;
		GetExitCodeProcess(child.hProcess, &code);
		return code;
	}
}
