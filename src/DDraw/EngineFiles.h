#pragma once

// The engine's calls that the guards of its binary files read and keep them with, declared once. Those taHPI.h
// already names are used through it: the close (fclose_HPI, 0x4BB5D0), the length of an open file (filelen_HPI,
// 0x4BBD00), the read (read_HPI, 0x4BB7C0), the length of a file by its path (filelength_HPI, 0x4BBC40) and the
// read of a whole file (readfile_HPI, 0x4BBE50), the last two typed here as the guards call them.

#include <windows.h>

#include <stdexcept>
#include <vector>

#include "tamem.h"
#include "taHPI.h"

typedef void* (__cdecl *EngineAllocFn)(const char* tag, DWORD bytes);              // the engine's memory
typedef void (__cdecl *EngineFreeFn)(void* block);
typedef POPENTAFILE (__stdcall *EngineOpenFn)(const char* path);                    // null for a missing file
typedef int (__stdcall *EngineSeekFn)(POPENTAFILE file, int at);
typedef void (__stdcall *EngineFatalFn)(const char* text);                          // a message box, then exit(1)
typedef void (__stdcall *EnginePathFn)(char* out, const char* folder, const char* name, const char* extension);

const EngineAllocFn EngineAlloc = reinterpret_cast<EngineAllocFn>(0x004D83B0u);
const EngineFreeFn EngineFree = reinterpret_cast<EngineFreeFn>(0x004D85A0u);
// Not fopen_HPI, which is 0x4BB2E0 and takes a mode as well.
const EngineOpenFn EngineOpen = reinterpret_cast<EngineOpenFn>(0x004BB5B0u);
const EngineSeekFn EngineSeek = reinterpret_cast<EngineSeekFn>(0x004BB710u);
const EngineFatalFn EngineFatal = reinterpret_cast<EngineFatalFn>(0x004B6290u);
// A game file's path from its folder, name and extension. Called only, not compared: PathGuard replaces it
// whole, and keeps how it is called.
const EnginePathFn EnginePath = reinterpret_cast<EnginePathFn>(0x004290F0u);

// While there is one, memory the engine cannot give is null. Otherwise its handler ends the game (0x4D8409, 0x4D8543):
// an archive's entry can say it unpacks to 2 GB.
class MayLackMemory
{
public:
	MayLackMemory() : m_handler(Handler(nullptr)) {}
	~MayLackMemory() { Handler(m_handler); }
	MayLackMemory(const MayLackMemory&) = delete;
	MayLackMemory& operator=(const MayLackMemory&) = delete;

private:
	static void* Handler(void* handler) { return reinterpret_cast<void* (__cdecl*)(void*)>(0x004D8E50u)(handler); }   // the one before it

	void* const m_handler;
};

inline void* __cdecl AllocOrNull(const char* tag, DWORD bytes)
{
	const MayLackMemory may;
	return EngineAlloc(tag, bytes);
}

// The whole file in a block of the engine's, `size` its length; null for a missing one.
inline BYTE* EngineReadFile(const char* path, int* size)
{
	return reinterpret_cast<BYTE*>(readfile_HPI(const_cast<char*>(path), reinterpret_cast<unsigned int*>(size)));
}

inline unsigned int EngineLength(const char* path) { return filelength_HPI(const_cast<char*>(path)); }

// False for a missing file. One that cannot be read is empty, and so is one too large to hold; what
// cannot be read of one is left out. `spare`: room kept past it, for what the caller adds.
inline bool ReadWhole(const char* path, std::vector<BYTE>& bytes, size_t spare = 0)
{
	const POPENTAFILE file = EngineOpen(path);
	if (!file)
		return false;
	const int size = filelen_HPI(file);
	try
	{
		bytes.reserve((size > 0 ? size : 0) + spare);
		bytes.resize(size > 0 ? size : 0);
	}
	catch (const std::exception&)             // bad_alloc, or length_error past what a vector holds
	{
		bytes.clear();
		fclose_HPI(file);
		return true;
	}
	const int got = bytes.empty() ? 0 : read_HPI(file, bytes.data(), size);
	fclose_HPI(file);
	if (got < size)
		bytes.resize(got > 0 ? got : 0);
	return true;
}
