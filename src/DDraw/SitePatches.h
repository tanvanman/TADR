#pragma once

#include <windows.h>

#include <cstdarg>
#include <cstdio>
#include <memory>
#include <vector>

#include "FunctionPatch.h"

class SingleHook;

// Pieces of the engine's code replaced by ours, all restored together: the patches of one guard.
class SitePatches
{
public:
	SitePatches();
	~SitePatches();

	// True when nothing is placed yet and every range the guard relies on is the stock code. Otherwise
	// nothing must be placed; a range that differs is logged, with what is then left unguarded:
	// "<tag> DISABLED: <range> is not the stock code; <risk> can still crash the game".
	template <size_t N> bool Ready(const char* tag, const StockRange (&relied)[N], const char* risk) const
	{
		return Ready(tag, relied, N, risk);
	}

	// `length`: of the instructions replaced, five bytes or more; the rest are nops.
	void Call(DWORD at, const void* to, DWORD length = 5);      // call to
	void Jump(DWORD at, const void* to);                        // jmp to
	void Write(DWORD at, const BYTE* bytes, DWORD length);
	// After the last one. False when a write did not take: all are then taken back, and that is logged.
	bool Placed(const char* tag);
	void Remove();
	bool Any() const { return !m_hooks.empty(); }

private:
	bool Ready(const char* tag, const StockRange* relied, size_t count, const char* risk) const;
	void Branch(BYTE opcode, DWORD at, const void* to, DWORD length);

	std::vector<std::unique_ptr<SingleHook>> m_hooks;
	DWORD m_failed = 0;                                         // where
};

// In place of the engine's sprintf (0x4E42B0) into a buffer of N bytes.
template <size_t N> int __cdecl PrintInto(char* out, const char* format, ...)
{
	va_list arguments;
	va_start(arguments, format);
	const int printed = _vsnprintf_s(out, N, _TRUNCATE, format, arguments);
	va_end(arguments);
	return printed;
}
