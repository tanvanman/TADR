#include "LeaverCargoFix.h"

#if LEAVER_CARGO_FIX_ENABLE

#include <windows.h>

#include <cstddef>
#include <memory>

#include "StockCode.h"
#include "UnitMessage.h"
#include "hook/hook.h"
#include "iddrawsurface.h"
#include "tafunctions.h"
#include "tamem.h"

static_assert(offsetof(UnitStruct, TransporterUnit_p) == 0x86, "UnitStruct::TransporterUnit_p moved");
static_assert(offsetof(UnitStruct, Owner_PlayerPtr0) == 0x96, "UnitStruct::Owner_PlayerPtr0 moved");
static_assert(offsetof(UnitStruct, UnitInGameIndex) == 0xA8, "UnitStruct::UnitInGameIndex moved");
static_assert(offsetof(PlayerStruct, My_PlayerType) == 0x73, "PlayerStruct::My_PlayerType moved");

namespace
{
	const BYTE kAttach = 0x0A, kDamage = 0x0B;
	const BYTE kCargoHit = 6;                      // damage kind: the carrier died, not by self-destruction (0x4867DA)

	typedef void (__stdcall* KillFn)(UnitStruct* unit, int kind);
	typedef void (__stdcall* DamageFn)(UnitStruct* attacker, UnitStruct* unit, int amount, int kind, int heading);
	typedef void (__stdcall* AttachFn)(UnitStruct* cargo, UnitStruct* carrier, int piece, int layer);
	typedef void (__stdcall* ApplyAttachFn)(const BYTE* msg);
	const KillFn        Kill        = reinterpret_cast<KillFn>(0x004864B0u);
	const DamageFn      Damage      = reinterpret_cast<DamageFn>(0x00489BB0u);       // applies and sends a hit
	const AttachFn      Attach      = reinterpret_cast<AttachFn>(0x0048AAC0u);       // sends an attach and applies it
	const ApplyAttachFn ApplyAttach = reinterpret_cast<ApplyAttachFn>(0x0048AB70u);  // only applies it

	bool g_teardown = false;                       // 0x485980 is freeing a unit

	// The players whose units this machine decides about, as the engine asks for it (0x486651, 0x489ECC).
	bool IsOurs(const UnitStruct* unit)
	{
		const PlayerStruct* const owner = unit->Owner_PlayerPtr0;
		return owner && owner->PlayerActive &&
			(owner->My_PlayerType == Player_LocalHuman || owner->My_PlayerType == Player_LocalAI);
	}

	// Still in its carrier: each call below comes before the detach.
	bool IsOthersBusiness(const UnitStruct* cargo)
	{
		const UnitStruct* const carrier = cargo->TransporterUnit_p;
		return g_teardown && carrier && !IsOurs(cargo) && !IsOurs(carrier);
	}

	void __stdcall FreeUnit(UnitStruct* unit, int kind)
	{
		g_teardown = true;
		Kill(unit, kind);
		g_teardown = false;
	}

	// The copy of the unit needs no damage: the teardown frees it too.
	void __stdcall HitCargo(UnitStruct* attacker, UnitStruct* cargo, int amount, int kind, int heading)
	{
		if (!IsOthersBusiness(cargo))
			Damage(attacker, cargo, amount, kind, heading);
	}

	// The destructor's loop ends when the carrier's list is empty, so the detach is still made here.
	void __stdcall DetachCargo(UnitStruct* cargo, UnitStruct* carrier, int piece, int layer)
	{
		if (!IsOthersBusiness(cargo))
		{
			Attach(cargo, carrier, piece, layer);
			return;
		}
		const WORD unit = static_cast<WORD>(cargo->UnitInGameIndex);
		const BYTE msg[7] = { kAttach, LOBYTE(unit), HIBYTE(unit), 0, 0, static_cast<BYTE>(piece), static_cast<BYTE>(layer) };
		ApplyAttach(msg);
	}

	struct Call
	{
		DWORD       site, target;
		const void* to;
		BYTE        rel[4];
		std::unique_ptr<SingleHook> hook;
	};

	Call g_calls[] =
	{
		{ 0x004859A8u, 0x004864B0u, &FreeUnit },       // the teardown's walk over the units
		{ 0x0048680Bu, 0x00489BB0u, &HitCargo },       // the destructor's cargo loop
		{ 0x0048681Du, 0x0048AAC0u, &DetachCargo },
		{ 0x004867CBu, 0x0048AAC0u, &DetachCargo },    // the destructor of a unit that is itself carried
	};
}

namespace LeaverCargoFix
{
	void Install()
	{
		if (g_calls[0].hook)
			return;
		for (const Call& call : g_calls)
		{
			if (!StockCode::CallsTo(call.site, call.target))
			{
				IDDrawSurface::OutptFmtTxt("[LeaverCargoFix] DISABLED: unexpected TotalA.exe bytes at 0x%08X", call.site);
				return;
			}
		}
		for (Call& call : g_calls)
		{
			if (!StockCode::Redirect(call.hook, call.rel, call.site, call.to))
			{
				Shutdown();
				IDDrawSurface::OutptFmtTxt("[LeaverCargoFix] DISABLED: can't patch 0x%08X", call.site);
				return;
			}
		}
		IDDrawSurface::OutptTxt("[LeaverCargoFix] installed");
	}

	void Shutdown()
	{
		for (Call& call : g_calls)
			call.hook.reset();
	}

	bool Ignores(const std::uint8_t* msg)
	{
		const bool hit    = msg[0] == kDamage && msg[8] == kCargoHit;
		const bool detach = msg[0] == kAttach && UnitMessage::Word(msg, 3) == 0;
		const unsigned index = UnitMessage::Word(msg, 1);
		if (!(hit || detach) || !index)
			return false;
		const UnitStruct* const unit = &(*TAmainStruct_PtrPtr)->BeginUnitsArray_p[index];
		const UnitStruct* const carrier = unit->TransporterUnit_p;
		return carrier && IsOurs(unit) && IsOurs(carrier);
	}
}

#endif
