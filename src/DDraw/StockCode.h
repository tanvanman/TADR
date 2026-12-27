#pragma once

// What a module checks before and after it places a byte: that a call they follow or
// redirect still goes where the stock exe sends it, and that each write took. The fingerprints of
// the code they mirror are FunctionPatch.h's StockRange.

#include <cstring>
#include <memory>

#include "hook/hook.h"

namespace StockCode
{
	inline bool CallsTo(DWORD site, DWORD target)
	{
		const BYTE* p = reinterpret_cast<const BYTE*>(site);
		return p[0] == 0xE8 && site + 5 + *reinterpret_cast<const LONG*>(p + 1) == target;
	}

	// SingleHook reports nothing: the bytes it meant to write, read back where they went.
	inline bool Placed(const SingleHook* hook, DWORD len)
	{
		return std::memcmp(hook->m_AddrToHook, hook->m_NewBytes_Pbyte, len) == 0;
	}

	// The call at `site` sent to `to`: its rel32 rewritten.
	inline bool Redirect(std::unique_ptr<SingleHook>& hook, BYTE* rel, DWORD site, const void* to)
	{
		*reinterpret_cast<LONG*>(rel) = (LONG)(reinterpret_cast<DWORD>(to) - (site + 5));
		hook.reset(new SingleHook(site + 1, 4, INLINE_UNPROTECTEVINMENT, rel));
		FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<LPCVOID>(site), 5);
		return Placed(hook.get(), 4);
	}

	// The whole instructions in the `len` bytes at `site` replaced by a jump to `stub`, and nops.
	inline bool Jump(std::unique_ptr<SingleHook>& hook, DWORD site, DWORD len, void (*stub)())
	{
		hook.reset(new SingleHook(site, len, INLINE_SINGLEJMP, reinterpret_cast<LPBYTE>(stub)));
		FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<LPCVOID>(site), len);
		return Placed(hook.get(), len);
	}

	// An observer at `site`, whose first `len` bytes are whole instructions.
	inline bool Observe(std::unique_ptr<InlineSingleHook>& hook, DWORD site, DWORD len, InlineX86HookRouter router)
	{
		hook.reset(new InlineSingleHook(site, len, INLINE_5BYTESLAGGERJMP, router));
		FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<LPCVOID>(site), len);
		return Placed(hook.get(), 5);
	}
}
