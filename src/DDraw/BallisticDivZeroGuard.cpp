#include "BallisticDivZeroGuard.h"

#if BALLISTIC_DIVZERO_GUARD_ENABLE

#include <windows.h>

#include <cstddef>
#include <cstring>
#include <memory>

#include "hook/hook.h"
#include "iddrawsurface.h"
#include "tamem.h"

// The stub addresses a weapon slot (ESI) and its WeaponStruct with literal offsets. A slot starts 0x0C
// before its WeaponStruct pointer.
static_assert(offsetof(UnitStruct, Weapon1Heading) - offsetof(UnitStruct, Weapon1) + 0x0C == 0x16, "slot heading moved");
static_assert(offsetof(UnitStruct, Weapon1Pitch) - offsetof(UnitStruct, Weapon1) + 0x0C == 0x18, "slot pitch moved");
static_assert(offsetof(WeaponStruct, weaponvelocity) == 0x68, "WeaponStruct::weaponvelocity moved");
static_assert(offsetof(WeaponStruct, WeaponTypeMask) == 0x111, "WeaponStruct::WeaponTypeMask moved");
static_assert(WTM_BurnBlow == 0x00800000u, "burnblow bit moved");

static DWORD g_mulCos = 0x004B7123u;    // int __cdecl MulCos(angle (low word), speed)
static DWORD g_resume = 0x0049CE57u;    // mov cx,[esi+18h]: the function's first read of the pitch

// Replaces 0x49CE4F mov ax,[esi+16h] / mov [edi+36h],ax. ESI = slot, EDI = projectile. EAX, ECX, EDX
// and the flags are dead here: each is rewritten before it is read (0x49CE4F-0x49CE68).
static __declspec(naked) void ClampPitchStub()
{
	__asm
	{
		mov   edx, [esi + 0x0C]                      // WeaponStruct*
		test  dword ptr [edx + 0x111], 0x00800000    // burnblow: the only path with the divide
		jz    replay
		push  dword ptr [edx + 0x68]                 // the same inputs as the engine's call at 0x49CE99
		movzx ecx, word ptr [esi + 0x18]
		push  ecx
		call  dword ptr [g_mulCos]
		add   esp, 8
		test  eax, eax
		jnz   replay
		mov   ax, 0x3FDF                             // table entry 255 = +101
		cmp   word ptr [esi + 0x18], 0x8000
		jb    store
		mov   ax, 0xC060                             // table entry 1 = +101
	store:
		mov   [esi + 0x18], ax
	replay:
		mov   ax, [esi + 0x16]
		mov   [edi + 0x36], ax
		jmp   dword ptr [g_resume]
	}
}

namespace
{
	struct Span
	{
		DWORD addr;
		const BYTE* bytes;
		size_t len;
	};

	// 0x49CE2E-0x49CE74: ESI = slot, EBX = unit, the call 0x49C740, the splice and the pitch reads after it.
	const BYTE kEntry[] = {
		0x8B, 0x5C, 0x24, 0x18, 0x8B, 0x74, 0x24, 0x14, 0x8B, 0x81, 0x47, 0x8A,
		0x03, 0x00, 0x8B, 0x4C, 0x24, 0x1C, 0x8B, 0x56, 0x0C, 0x53, 0x50, 0x6A,
		0x00, 0x51, 0x52, 0x57, 0xE8, 0xF1, 0xF8, 0xFF, 0xFF, 0x66, 0x8B, 0x46,
		0x16, 0x66, 0x89, 0x47, 0x36, 0x66, 0x8B, 0x4E, 0x18, 0x66, 0x89, 0x4F,
		0x38, 0x8B, 0x56, 0x0C, 0x8B, 0x46, 0x10, 0x8B, 0x4A, 0x68, 0x33, 0xD2,
		0xF7, 0xF1, 0x51, 0x66, 0x8B, 0x4E, 0x18, 0x51, 0x8B, 0xE8, 0xA1,
	};
	// 0x49CE8D-0x49CEA6: h = MulCos([esi+18h], [weapon+68h]), kept in EBP.
	const BYTE kHorizSpeed[] = {
		0x8B, 0x56, 0x0C, 0x66, 0x8B, 0x4E, 0x18, 0x8B, 0x42, 0x68, 0x50, 0x51,
		0xE8, 0x85, 0xA2, 0x01, 0x00, 0x66, 0x8B, 0x56, 0x16, 0x83, 0xC4, 0x08,
		0x8B, 0xE8,
	};
	// 0x49CEC6-0x49CED9: the burnblow test (WeaponTypeMask bit 23).
	const BYTE kBurnblowTest[] = {
		0x8B, 0x46, 0x0C, 0x83, 0xC4, 0x08, 0x8B, 0x88, 0x11, 0x01, 0x00, 0x00,
		0xC1, 0xE9, 0x17, 0xF6, 0xC1, 0x01, 0x74, 0x4F,
	};
	// 0x49CF13-0x49CF1A: __ftol; cdq; idiv ebp.
	const BYTE kDivide[] = { 0xE8, 0x88, 0x74, 0x04, 0x00, 0x99, 0xF7, 0xFD };
	// 0x4B7123-0x4B7159: MulCos, whole.
	const BYTE kMulCos[] = {
		0x55, 0x8B, 0xEC, 0x56, 0x53, 0x52, 0x8D, 0x35, 0x00, 0x9F, 0x50, 0x00,
		0x0F, 0xB7, 0x5D, 0x08, 0x81, 0xC3, 0x20, 0x40, 0x00, 0x00, 0xC1, 0xEB,
		0x06, 0x81, 0xE3, 0xFE, 0x03, 0x00, 0x00, 0x0F, 0xBF, 0x04, 0x33, 0xF7,
		0x6D, 0x0C, 0x05, 0x00, 0x10, 0x00, 0x00, 0x83, 0xD2, 0x00, 0x0F, 0xAC,
		0xD0, 0x0D, 0x5A, 0x5B, 0x5E, 0xC9, 0xC3,
	};
	// Table entries 0-1 and 255-256: the zeros, and the +101 entries the replacement pitches use.
	const BYTE kTableLow[] = { 0x00, 0x00, 0x65, 0x00 };
	const BYTE kTableMid[] = { 0x65, 0x00, 0x00, 0x00 };

	const Span kSpans[] =
	{
		{ 0x0049CE2Eu, kEntry,        sizeof(kEntry) },
		{ 0x0049CE8Du, kHorizSpeed,   sizeof(kHorizSpeed) },
		{ 0x0049CEC6u, kBurnblowTest, sizeof(kBurnblowTest) },
		{ 0x0049CF13u, kDivide,       sizeof(kDivide) },
		{ 0x004B7123u, kMulCos,       sizeof(kMulCos) },
		{ 0x00509F00u, kTableLow,     sizeof(kTableLow) },
		{ 0x0050A0FEu, kTableMid,     sizeof(kTableMid) },
	};

	const DWORD kSpliceAddr = 0x0049CE4Fu;
	const DWORD kSpliceLen = 8;         // mov ax,[esi+16h] / mov [edi+36h],ax

	bool g_installed = false;
	std::unique_ptr<SingleHook> g_hook;

	bool ReadBytes(DWORD addr, BYTE* out, size_t len)
	{
		__try
		{
			std::memcpy(out, reinterpret_cast<const void*>(addr), len);
			return true;
		}
		__except (EXCEPTION_EXECUTE_HANDLER)
		{
			return false;
		}
	}

	bool SpanMatches(const Span& span)
	{
		BYTE bytes[128];
		return span.len <= sizeof(bytes) && ReadBytes(span.addr, bytes, span.len) &&
			std::memcmp(bytes, span.bytes, span.len) == 0;
	}

	bool SpliceReadsBack()
	{
		BYTE bytes[kSpliceLen];
		if (!ReadBytes(kSpliceAddr, bytes, kSpliceLen) || bytes[0] != 0xE9)
			return false;
		DWORD rel = 0;
		std::memcpy(&rel, bytes + 1, sizeof(rel));
		if (rel != reinterpret_cast<DWORD>(&ClampPitchStub) - (kSpliceAddr + 5))
			return false;
		for (DWORD i = 5; i < kSpliceLen; ++i)
			if (bytes[i] != 0x90)
				return false;
		return true;
	}
}

namespace BallisticDivZeroGuard
{
	void Install()
	{
		if (g_installed)
			return;

		for (const Span& span : kSpans)
		{
			if (!SpanMatches(span))
			{
				IDDrawSurface::OutptFmtTxt("[BallisticDivZeroGuard] DISABLED: unexpected TotalA.exe bytes in 0x%08X..0x%08X",
					span.addr, span.addr + static_cast<DWORD>(span.len));
				return;
			}
		}

		g_hook.reset(new SingleHook(kSpliceAddr, kSpliceLen, INLINE_SINGLEJMP,
			reinterpret_cast<LPBYTE>(&ClampPitchStub)));
		FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<LPCVOID>(kSpliceAddr), kSpliceLen);

		// SingleHook::Hook() reports nothing: compare memory with what was asked for.
		if (!SpliceReadsBack())
		{
			g_hook.reset();
			IDDrawSurface::OutptTxt("[BallisticDivZeroGuard] DISABLED: the splice at 0x0049CE4F did not read back; restored");
			return;
		}

		g_installed = true;
		IDDrawSurface::OutptTxt("[BallisticDivZeroGuard] installed: 0x49CE4F, read back OK");
	}

	void Shutdown()
	{
		g_hook.reset();
		g_installed = false;
	}
}

#endif // BALLISTIC_DIVZERO_GUARD_ENABLE
