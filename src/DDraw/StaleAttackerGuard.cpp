#include "StaleAttackerGuard.h"

#if STALE_ATTACKER_GUARD_ENABLE

#include <windows.h>

#include <cstddef>
#include <cstring>
#include <memory>

#include "hook/hook.h"
#include "iddrawsurface.h"

static_assert(offsetof(TAdynmemStruct, BeginUnitsArray_p) == 0x14357, "TAdynmemStruct::BeginUnitsArray_p moved");
static_assert(offsetof(TAdynmemStruct, EndOfUnitsArray_p) == 0x1435B, "TAdynmemStruct::EndOfUnitsArray_p moved");
static_assert(offsetof(UnitStruct, UnitID) == 0xA6, "UnitStruct::UnitID moved");
static_assert(offsetof(UnitStruct, Attacker_p) == 0xF0, "UnitStruct::Attacker_p moved");
static_assert(offsetof(UnitStruct, UnitSelected) == 0x110, "UnitStruct::UnitSelected moved");
static_assert(offsetof(UnitOrdersStruct, mask) == 0x4E, "UnitOrdersStruct::mask moved");

namespace
{
	// ApplyUnitDamage (0x00489CE0), storing non-null attacker into victim->Attacker_p.
	// Disjoint from RepairHealthSync (0x00489CE0), VeterancyHack (0x00489C16),
	// and recorder damage hooks (0x00489CF5, 0x00489D3F, 0x00489D59).
	const DWORD kDamageSetAttackerAddr = 0x00489DBAu;
	// 00489DBA: mov [esi+0xF0], ebx (6 bytes, position-independent)
	const BYTE kExpectedDamageSetAttackerBytes[6] = {
		0x89, 0x9E, 0xF0, 0x00, 0x00, 0x00
	};

	// Save-game unit load (0x00487080): store right after the recursive `call 0x00487080` at
	// 0x0048720D that returns the loaded attacker UnitStruct* (possibly null) into Attacker_p.
	// Disjoint from unitrotate (0x0048718E).
	const DWORD kSaveLoadSetAttackerAddr = 0x00487212u;
	// 00487212: mov [esi+0xF0], eax (6 bytes, position-independent)
	const BYTE kExpectedSaveLoadSetAttackerBytes[6] = {
		0x89, 0x86, 0xF0, 0x00, 0x00, 0x00
	};

	// ApplyUnitDeath (0x004866D0), immediately after `push esi; call ClearUnitRefs` (0x00486D74..0x00486D79).
	// Disjoint from TransportedExplosions (0x00486D55) and TABugFix::FixFactoryExplosionsRecycleUnitId (0x00486DC1).
	const DWORD kDeathClearAttackerAddr = 0x00486D7Au;
	// 00486D7A: mov ecx, [esi+0x9A] (6 bytes, position-independent)
	const BYTE kExpectedDeathClearAttackerBytes[6] = {
		0x8B, 0x8E, 0x9A, 0x00, 0x00, 0x00
	};

	// FollowGroundOrder (0x00406300), state 1 entry loading order->target->Attacker_p.
	// Disjoint from GroundToAirGuard (0x00406350, 0x00406618) and TABugFix::FixedPositionGuardingCons (0x004066AC).
	const DWORD kFollowGroundAttackerAddr = 0x00406381u;
	const DWORD kFollowGroundSkipRetaliateAddr = 0x004064C2u;
	// 00406381: mov eax, [eax+0xF0] (6 bytes, position-independent)
	const BYTE kExpectedFollowGroundAttackerBytes[6] = {
		0x8B, 0x80, 0xF0, 0x00, 0x00, 0x00
	};

	// VtolFollowOrder (0x0040FBE0), state 2 entry loading order->target->Attacker_p.
	const DWORD kVtolFollowAttackerAddr = 0x0040FD29u;
	const DWORD kVtolFollowSkipRetaliateAddr = 0x0040FE68u;
	// 0040FD29: mov eax, [ecx+0xF0] (6 bytes, position-independent)
	const BYTE kExpectedVtolFollowAttackerBytes[6] = {
		0x8B, 0x81, 0xF0, 0x00, 0x00, 0x00
	};

	StaleAttackerGuard::AttackerTracker g_tracker;
	std::unique_ptr<InlineSingleHook> g_damageSetAttackerHook;
	std::unique_ptr<InlineSingleHook> g_saveLoadSetAttackerHook;
	std::unique_ptr<InlineSingleHook> g_deathClearAttackerHook;
	std::unique_ptr<InlineSingleHook> g_followGroundAttackerHook;
	std::unique_ptr<InlineSingleHook> g_vtolFollowAttackerHook;
	bool g_installed = false;

	bool HasExpectedBytes(DWORD address, const BYTE* expected, size_t length)
	{
		if (std::memcmp(reinterpret_cast<const void*>(address), expected, length) == 0)
			return true;

		IDDrawSurface::OutptFmtTxt(
			"[StaleAttackerGuard] disabled: unexpected TotalA.exe bytes at 0x%08X",
			address);
		return false;
	}

	int __stdcall DamageSetAttackerProc(PInlineX86StackBuffer buf)
	{
		// At 0x00489DBA: Esi = damaged UnitStruct* victim, Ebx = non-null UnitStruct* attacker.
		TAdynmemStruct* const taPtr = *reinterpret_cast<TAdynmemStruct**>(0x00511DE8u);
		const UnitStruct* const victim = reinterpret_cast<const UnitStruct*>(buf->Esi);
		const UnitStruct* const attacker = reinterpret_cast<const UnitStruct*>(buf->Ebx);
		g_tracker.OnSetAttacker(taPtr, victim, attacker);
		return 0;
	}

	int __stdcall SaveLoadSetAttackerProc(PInlineX86StackBuffer buf)
	{
		// At 0x00487212: Esi = loaded UnitStruct* victim, Eax = loaded UnitStruct* attacker (may be null).
		TAdynmemStruct* const taPtr = *reinterpret_cast<TAdynmemStruct**>(0x00511DE8u);
		const UnitStruct* const victim = reinterpret_cast<const UnitStruct*>(buf->Esi);
		const UnitStruct* const attacker = reinterpret_cast<const UnitStruct*>(buf->Eax);
		g_tracker.OnSetAttacker(taPtr, victim, attacker);
		return 0;
	}

	int __stdcall DeathClearAttackerProc(PInlineX86StackBuffer buf)
	{
		// At 0x00486D7A: Esi = dying UnitStruct* victim.
		TAdynmemStruct* const taPtr = *reinterpret_cast<TAdynmemStruct**>(0x00511DE8u);
		const UnitStruct* const victim = reinterpret_cast<const UnitStruct*>(buf->Esi);
		g_tracker.ClearAttackerReferences(taPtr, victim);
		return 0;
	}

	int __stdcall FollowGroundAttackerProc(PInlineX86StackBuffer buf)
	{
		// At 0x00406381: Eax = guarded UnitStruct*, Ebx = guard UnitOrdersStruct*, Edi = guarder UnitStruct*.
		// 0x004064C2 reloads Eax from [Ebx+0x16] and expects the same stack depth as 0x00406381.
		UnitStruct* const guardedUnit = reinterpret_cast<UnitStruct*>(buf->Eax);
		UnitOrdersStruct* const guardOrder = reinterpret_cast<UnitOrdersStruct*>(buf->Ebx);
		const bool hadAttacker = (guardedUnit != nullptr && guardedUnit->Attacker_p != nullptr);
		if (StaleAttackerGuard::SanitizeGuardAttacker(guardedUnit, guardOrder))
			return 0;

		if (hadAttacker)
		{
			TAdynmemStruct* const taPtr = *reinterpret_cast<TAdynmemStruct**>(0x00511DE8u);
			g_tracker.OnSetAttacker(taPtr, guardedUnit, nullptr);
		}
		buf->rtnAddr_Pvoid = reinterpret_cast<LPVOID>(kFollowGroundSkipRetaliateAddr);
		return X86STRACKBUFFERCHANGE;
	}

	int __stdcall VtolFollowAttackerProc(PInlineX86StackBuffer buf)
	{
		// At 0x0040FD29: Ecx = guarded UnitStruct*, Ebx = guard UnitOrdersStruct*, Esi = guarder UnitStruct*.
		// 0x0040FE68 reloads Edx from [Ebx+0x16] and expects the same stack depth as 0x0040FD29.
		UnitStruct* const guardedUnit = reinterpret_cast<UnitStruct*>(buf->Ecx);
		UnitOrdersStruct* const guardOrder = reinterpret_cast<UnitOrdersStruct*>(buf->Ebx);
		const bool hadAttacker = (guardedUnit != nullptr && guardedUnit->Attacker_p != nullptr);
		if (StaleAttackerGuard::SanitizeGuardAttacker(guardedUnit, guardOrder))
			return 0;

		if (hadAttacker)
		{
			TAdynmemStruct* const taPtr = *reinterpret_cast<TAdynmemStruct**>(0x00511DE8u);
			g_tracker.OnSetAttacker(taPtr, guardedUnit, nullptr);
		}
		buf->rtnAddr_Pvoid = reinterpret_cast<LPVOID>(kVtolFollowSkipRetaliateAddr);
		return X86STRACKBUFFERCHANGE;
	}
}

namespace StaleAttackerGuard
{
	void Install()
	{
		if (g_installed)
			return;

		if (!HasExpectedBytes(kDamageSetAttackerAddr, kExpectedDamageSetAttackerBytes, sizeof(kExpectedDamageSetAttackerBytes))
			|| !HasExpectedBytes(kSaveLoadSetAttackerAddr, kExpectedSaveLoadSetAttackerBytes, sizeof(kExpectedSaveLoadSetAttackerBytes))
			|| !HasExpectedBytes(kDeathClearAttackerAddr, kExpectedDeathClearAttackerBytes, sizeof(kExpectedDeathClearAttackerBytes))
			|| !HasExpectedBytes(kFollowGroundAttackerAddr, kExpectedFollowGroundAttackerBytes, sizeof(kExpectedFollowGroundAttackerBytes))
			|| !HasExpectedBytes(kVtolFollowAttackerAddr, kExpectedVtolFollowAttackerBytes, sizeof(kExpectedVtolFollowAttackerBytes)))
		{
			return;
		}

		g_damageSetAttackerHook.reset(new InlineSingleHook(
			kDamageSetAttackerAddr,
			static_cast<int>(sizeof(kExpectedDamageSetAttackerBytes)),
			INLINE_5BYTESLAGGERJMP,
			DamageSetAttackerProc));
		g_saveLoadSetAttackerHook.reset(new InlineSingleHook(
			kSaveLoadSetAttackerAddr,
			static_cast<int>(sizeof(kExpectedSaveLoadSetAttackerBytes)),
			INLINE_5BYTESLAGGERJMP,
			SaveLoadSetAttackerProc));
		g_deathClearAttackerHook.reset(new InlineSingleHook(
			kDeathClearAttackerAddr,
			static_cast<int>(sizeof(kExpectedDeathClearAttackerBytes)),
			INLINE_5BYTESLAGGERJMP,
			DeathClearAttackerProc));
		g_followGroundAttackerHook.reset(new InlineSingleHook(
			kFollowGroundAttackerAddr,
			static_cast<int>(sizeof(kExpectedFollowGroundAttackerBytes)),
			INLINE_5BYTESLAGGERJMP,
			FollowGroundAttackerProc));
		g_vtolFollowAttackerHook.reset(new InlineSingleHook(
			kVtolFollowAttackerAddr,
			static_cast<int>(sizeof(kExpectedVtolFollowAttackerBytes)),
			INLINE_5BYTESLAGGERJMP,
			VtolFollowAttackerProc));
		g_installed = true;
	}

	void Shutdown()
	{
		if (!g_installed)
			return;

		g_vtolFollowAttackerHook.reset();
		g_followGroundAttackerHook.reset();
		g_deathClearAttackerHook.reset();
		g_saveLoadSetAttackerHook.reset();
		g_damageSetAttackerHook.reset();
		g_tracker.Reset();
		g_installed = false;
	}
}

#endif
