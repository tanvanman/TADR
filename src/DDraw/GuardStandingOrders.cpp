#include "GuardStandingOrders.h"

#if GUARD_STANDING_ORDERS_ENABLE

#include <windows.h>

#include <cstddef>
#include <cstring>
#include <memory>

#include "hook/hook.h"
#include "iddrawsurface.h"

static_assert(offsetof(UnitStruct, Weapon1) == 0x10, "UnitStruct::Weapon1 moved");
static_assert(offsetof(UnitStruct, Weapon1Valid) == 0x1F, "UnitStruct::Weapon1Valid moved");
static_assert(offsetof(UnitStruct, Weapon2) == 0x2C, "UnitStruct::Weapon2 moved");
static_assert(offsetof(UnitStruct, Weapon2Valid) == 0x3B, "UnitStruct::Weapon2Valid moved");
static_assert(offsetof(UnitStruct, Weapon3) == 0x48, "UnitStruct::Weapon3 moved");
static_assert(offsetof(UnitStruct, Weapon3Valid) == 0x57, "UnitStruct::Weapon3Valid moved");
static_assert(offsetof(UnitStruct, UnitOrders) == 0x5C, "UnitStruct::UnitOrders moved");
static_assert(offsetof(UnitStruct, XPos) == 0x6C, "UnitStruct::XPos moved");
static_assert(offsetof(UnitStruct, YPos) == 0x74, "UnitStruct::YPos moved");
static_assert(offsetof(UnitStruct, UnitType) == 0x92, "UnitStruct::UnitType moved");
static_assert(offsetof(UnitStruct, UnitID) == 0xA6, "UnitStruct::UnitID moved");
static_assert(offsetof(UnitStruct, UnitSelected) == 0x110, "UnitStruct::UnitSelected moved");
static_assert(offsetof(UnitDefStruct, nManeuverLeashLength) == 0x214, "UnitDefStruct::nManeuverLeashLength moved");
static_assert(offsetof(UnitDefStruct, wpri_badTargetCategory_MaskAryPtr) == 0x231, "UnitDefStruct::wpri_badTargetCategory moved");
static_assert(offsetof(UnitDefStruct, wsec_badTargetCategory_MaskAryPtr) == 0x235, "UnitDefStruct::wsec_badTargetCategory moved");
static_assert(offsetof(UnitDefStruct, wspe_badTargetCategory_MaskAryPtr) == 0x239, "UnitDefStruct::wspe_badTargetCategory moved");
static_assert(offsetof(UnitOrdersStruct, AttackTargat) == 0x16, "UnitOrdersStruct::AttackTargat moved");
static_assert(offsetof(UnitOrdersStruct, LeashOriginX) == 0x2E, "UnitOrdersStruct::LeashOriginX moved");
static_assert(offsetof(UnitOrdersStruct, LeashOriginZ) == 0x30, "UnitOrdersStruct::LeashOriginZ moved");
static_assert(offsetof(UnitOrdersStruct, OrderParam3) == 0x3E, "UnitOrdersStruct::OrderParam3 moved");
static_assert(offsetof(UnitOrdersStruct, mask) == 0x4E, "UnitOrdersStruct::mask moved");
static_assert(offsetof(WeaponStruct, WeaponTypeMask) == 0x111, "WeaponStruct::WeaponTypeMask moved");

namespace
{
	typedef int(__stdcall* IssueAutoAttackFn)(UnitStruct* unit, UnitStruct* target, int force);
	typedef UnitStruct* (__stdcall* GetWeaponTargetUnitFn)(UnitStruct* unit, int weaponIndex);
	typedef int(__stdcall* WeaponCanReachUnitFn)(UnitStruct* unit, UnitStruct* target, unsigned int weaponIndex);
	typedef void(__stdcall* SetWeaponTargetUnitFn)(UnitStruct* unit, UnitStruct* target, int weaponIndex);

	const IssueAutoAttackFn IssueAutoAttack = reinterpret_cast<IssueAutoAttackFn>(0x0043B1F0u);
	const GetWeaponTargetUnitFn GetWeaponTargetUnit = reinterpret_cast<GetWeaponTargetUnitFn>(0x0048A190u);
	const WeaponCanReachUnitFn WeaponCanReachUnit = reinterpret_cast<WeaponCanReachUnitFn>(0x0049ABB0u);
	const SetWeaponTargetUnitFn SetWeaponTargetUnit = reinterpret_cast<SetWeaponTargetUnitFn>(0x0048A060u);

	// FollowGroundOrder (0x00406300) call site:
	//   004063F1: 6A 01             push 1
	//   004063F3: 50                push eax
	//   004063F4: 57                push edi
	//   004063F5: E8 F6 4D 03 00    call 0x0043B1F0
	//   004063FA: 85 C0             test eax, eax
	// Disjoint from GroundToAirGuard (0x00406350, 0x00406618) and TABugFix (0x004066AC),
	// as well as StaleAttackerGuard (0x00406381, companion PR #84).
	const DWORD kFollowGroundCallAddr = 0x004063F1u;
	const DWORD kFollowGroundAfterCallAddr = 0x004063FAu;
	const DWORD kFollowGroundSkipRetaliateAddr = 0x004064C2u;
	const BYTE kExpectedFollowGroundCallBytes[9] = {
		0x6A, 0x01, 0x50, 0x57, 0xE8, 0xF6, 0x4D, 0x03, 0x00
	};

	// VtolFollowOrder (0x0040FBE0) call site:
	//   0040FD97: 6A 01             push 1
	//   0040FD99: 50                push eax
	//   0040FD9A: 56                push esi
	//   0040FD9B: E8 50 B4 02 00    call 0x0043B1F0
	//   0040FDA0: 85 C0             test eax, eax
	// Disjoint from StaleAttackerGuard (0x0040FD29, companion PR #84).
	const DWORD kVtolFollowCallAddr = 0x0040FD97u;
	const DWORD kVtolFollowAfterCallAddr = 0x0040FDA0u;
	const DWORD kVtolFollowSkipRetaliateAddr = 0x0040FE68u;
	const BYTE kExpectedVtolFollowCallBytes[9] = {
		0x6A, 0x01, 0x50, 0x56, 0xE8, 0x50, 0xB4, 0x02, 0x00
	};

	std::unique_ptr<InlineSingleHook> g_followGroundCallHook;
	std::unique_ptr<InlineSingleHook> g_vtolFollowCallHook;
	bool g_installed = false;

	bool HasExpectedBytes(DWORD address, const BYTE* expected, size_t length)
	{
		if (std::memcmp(reinterpret_cast<const void*>(address), expected, length) == 0)
			return true;

		IDDrawSurface::OutptFmtTxt(
			"[GuardStandingOrders] disabled: unexpected TotalA.exe bytes at 0x%08X",
			address);
		return false;
	}

	WeaponStruct* GetWeaponDef(const UnitStruct* unit, int index)
	{
		switch (index)
		{
		case 0: return unit->Weapon1;
		case 1: return unit->Weapon2;
		case 2: return unit->Weapon3;
		default: return nullptr;
		}
	}

	unsigned char GetWeaponFlags(const UnitStruct* unit, int index)
	{
		switch (index)
		{
		case 0: return static_cast<unsigned char>(unit->Weapon1Valid);
		case 1: return static_cast<unsigned char>(unit->Weapon2Valid);
		case 2: return static_cast<unsigned char>(unit->Weapon3Valid);
		default: return 0;
		}
	}

	const unsigned long* GetBadTargetCategoryMask(const UnitDefStruct* def, int index)
	{
		if (def == nullptr)
			return nullptr;
		switch (index)
		{
		case 0: return def->wpri_badTargetCategory_MaskAryPtr;
		case 1: return def->wsec_badTargetCategory_MaskAryPtr;
		case 2: return def->wspe_badTargetCategory_MaskAryPtr;
		default: return nullptr;
		}
	}

	bool IsUnitTypeInMask(const unsigned long* mask, unsigned short unitTypeId)
	{
		if (mask == nullptr)
			return false;
		return (mask[unitTypeId >> 5] & (1ul << (unitTypeId & 31))) != 0;
	}

	// Mirrors ReactToAttack (0x00406F80 lines 52-60): aims only free, enabled, non-commandfire
	// weapons that can actually reach `attacker`, avoiding locking a Hold Position or out-of-leash
	// Maneuver unit's weapons onto an out-of-range attacker across the map.
	void AimReachableWeaponsAtAttacker(UnitStruct* unit, UnitStruct* attacker)
	{
		if (unit == nullptr || attacker == nullptr || unit->UnitType == nullptr)
			return;
		if ((attacker->UnitSelected & 0x10000000u) == 0 || attacker->UnitID == 0)
			return;

		for (int i = 0; i < 3; ++i)
		{
			const unsigned char flags = GetWeaponFlags(unit, i);
			if ((flags & 0x02u) == 0 || (flags & 0x10u) == 0)
				continue;

			const WeaponStruct* const weaponDef = GetWeaponDef(unit, i);
			if (weaponDef == nullptr || (weaponDef->WeaponTypeMask & (1u << 26)) != 0)
				continue;

			if (!WeaponCanReachUnit(unit, attacker, static_cast<unsigned int>(i)))
				continue;

			UnitStruct* const curTarget = GetWeaponTargetUnit(unit, i);
			const unsigned long* const badCats = GetBadTargetCategoryMask(unit->UnitType, i);
			if (curTarget == nullptr
				|| !WeaponCanReachUnit(unit, curTarget, static_cast<unsigned int>(i))
				|| IsUnitTypeInMask(badCats, static_cast<unsigned short>(curTarget->UnitID)))
			{
				SetWeaponTargetUnit(unit, attacker, i);
			}
		}
	}

	int HandleGuardRetaliation(
		PInlineX86StackBuffer buf,
		UnitStruct* unit,
		UnitStruct* attacker,
		UnitOrdersStruct* guardOrder,
		DWORD afterCallAddr,
		DWORD skipRetaliateAddr)
	{
		if (unit == nullptr || attacker == nullptr)
		{
			buf->rtnAddr_Pvoid = reinterpret_cast<LPVOID>(skipRetaliateAddr);
			return X86STRACKBUFFERCHANGE;
		}

		const GuardStandingOrders::Action action =
			GuardStandingOrders::ClassifyStandingOrders(unit->UnitSelected);

		if (action == GuardStandingOrders::Action::SkipAll)
		{
			buf->rtnAddr_Pvoid = reinterpret_cast<LPVOID>(skipRetaliateAddr);
			return X86STRACKBUFFERCHANGE;
		}

		if (action == GuardStandingOrders::Action::AimWeaponsOnly)
		{
			AimReachableWeaponsAtAttacker(unit, attacker);
			buf->rtnAddr_Pvoid = reinterpret_cast<LPVOID>(skipRetaliateAddr);
			return X86STRACKBUFFERCHANGE;
		}

		const UnitStruct* const leashAnchor =
			(guardOrder != nullptr && guardOrder->AttackTargat != nullptr)
				? guardOrder->AttackTargat
				: unit;

		if (action == GuardStandingOrders::Action::ChaseLeashed
			&& !GuardStandingOrders::IsWithinManeuverLeash(unit, leashAnchor))
		{
			AimReachableWeaponsAtAttacker(unit, attacker);
			buf->rtnAddr_Pvoid = reinterpret_cast<LPVOID>(skipRetaliateAddr);
			return X86STRACKBUFFERCHANGE;
		}

		UnitOrdersStruct* const previousHead = unit->UnitOrders;
		const int ordered = IssueAutoAttack(unit, attacker, 1);
		if (ordered != 0 && action == GuardStandingOrders::Action::ChaseLeashed)
		{
			GuardStandingOrders::ApplyManeuverLeash(unit, leashAnchor, previousHead, unit->UnitOrders);
			if (guardOrder != nullptr)
				guardOrder->mask &= ~0x10u;
		}

		// Redirecting to afterCallAddr with Eax = ordered preserves the stock 0x406414 / 0x40FDBA
		// fallback when IssueAutoAttack returns 0 (refused attack order).
		buf->Eax = static_cast<DWORD>(ordered);
		buf->rtnAddr_Pvoid = reinterpret_cast<LPVOID>(afterCallAddr);
		return X86STRACKBUFFERCHANGE;
	}

	int __stdcall FollowGroundCallProc(PInlineX86StackBuffer buf)
	{
		// At 0x004063F1: Edi = guarder UnitStruct*, Eax = attacker UnitStruct*, Ebx = Follow_Ground order.
		UnitStruct* const unit = reinterpret_cast<UnitStruct*>(buf->Edi);
		UnitStruct* const attacker = reinterpret_cast<UnitStruct*>(buf->Eax);
		UnitOrdersStruct* const guardOrder = reinterpret_cast<UnitOrdersStruct*>(buf->Ebx);
		return HandleGuardRetaliation(
			buf, unit, attacker, guardOrder, kFollowGroundAfterCallAddr, kFollowGroundSkipRetaliateAddr);
	}

	int __stdcall VtolFollowCallProc(PInlineX86StackBuffer buf)
	{
		// At 0x0040FD97: Esi = guarder UnitStruct*, Eax = attacker UnitStruct*, Ebx = VTOL_Follow order.
		UnitStruct* const unit = reinterpret_cast<UnitStruct*>(buf->Esi);
		UnitStruct* const attacker = reinterpret_cast<UnitStruct*>(buf->Eax);
		UnitOrdersStruct* const guardOrder = reinterpret_cast<UnitOrdersStruct*>(buf->Ebx);
		return HandleGuardRetaliation(
			buf, unit, attacker, guardOrder, kVtolFollowAfterCallAddr, kVtolFollowSkipRetaliateAddr);
	}
}

namespace GuardStandingOrders
{
	void Install()
	{
		if (g_installed)
			return;

		if (!HasExpectedBytes(kFollowGroundCallAddr, kExpectedFollowGroundCallBytes, sizeof(kExpectedFollowGroundCallBytes))
			|| !HasExpectedBytes(kVtolFollowCallAddr, kExpectedVtolFollowCallBytes, sizeof(kExpectedVtolFollowCallBytes)))
		{
			return;
		}

		g_followGroundCallHook.reset(new InlineSingleHook(
			kFollowGroundCallAddr,
			static_cast<int>(sizeof(kExpectedFollowGroundCallBytes)),
			INLINE_5BYTESLAGGERJMP,
			FollowGroundCallProc));
		g_vtolFollowCallHook.reset(new InlineSingleHook(
			kVtolFollowCallAddr,
			static_cast<int>(sizeof(kExpectedVtolFollowCallBytes)),
			INLINE_5BYTESLAGGERJMP,
			VtolFollowCallProc));
		g_installed = true;
	}

	void Shutdown()
	{
		if (!g_installed)
			return;

		g_vtolFollowCallHook.reset();
		g_followGroundCallHook.reset();
		g_installed = false;
	}
}

#endif
