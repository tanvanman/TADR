#include "UnitMessageGuard.h"

#include "config.h"

#include <windows.h>

#include <cstddef>
#include <cstring>
#include <memory>

#include "ExtraWeapons.h"
#include "LeaverCargoFix.h"
#include "LuaUnits.h"
#include "StockCode.h"
#include "UnitMessage.h"
#include "UnitStateGuard.h"
#include "WeaponFiredExt.h"
#include "hook/hook.h"
#include "iddrawsurface.h"
#include "tafunctions.h"
#include "tamem.h"

static_assert(UnitMessage::kLineOfSight == WTM_LineOfSight && UnitMessage::kBallistic == WTM_Ballistic &&
	UnitMessage::kVLaunch == WTM_VLaunch && UnitMessage::kMapWeapon == WTM_Meteor &&
	UnitMessage::kDropped == WTM_Dropped && UnitMessage::kSelfPropelled == WTM_SelfPropelled &&
	UnitMessage::kBurnBlow == WTM_BurnBlow, "UnitMessage.h's weapon types are WTM_*");
static_assert(offsetof(UnitStruct, WeaponSlots) == 0x04 && sizeof(UnitWeaponSlot) == 0x1C &&
	offsetof(UnitWeaponSlot, Weapon) == 0x0C, "a weapon slot moved");
static_assert(offsetof(UnitStruct, Owner_PlayerPtr1) == 0xEC, "UnitStruct::Owner_PlayerPtr1 moved");
static_assert(offsetof(ProjectileStruct, AttackerUnitPtr) == 0x52, "ProjectileStruct::AttackerUnitPtr moved");
static_assert(sizeof(((TAdynmemStruct*)0)->Weapons) / sizeof(WeaponStruct) == 256, "a message's weapon byte indexes 256");

namespace
{
	const unsigned kStructure = 0x20000000;    // UnitStruct::UnitSelected bit 29: the type's bmcode is 0 (0x485A91)

	const DWORD kShotDispatch       = 0x0049D42Au;    // UnitIdentity's splice: the branch follows the slot's weapon
	const DWORD kBallisticPitch     = 0x0049CE4Fu;    // BallisticDivZeroGuard's splice: it moves a pitch of no speed
	const DWORD kFeatureCase        = 0x0045544Du;    // the case 0x0F, which the recorder's WeaponsIDPatch replaces
	const BYTE  kJmp                = 0xE9;

	typedef int    (__cdecl* MulCosFn)(DWORD angle, int length);
	typedef double (__cdecl* HypotFn)(double, double);
	const MulCosFn MulCos = reinterpret_cast<MulCosFn>(0x004B7123);
	const HypotFn  Hypot  = reinterpret_cast<HypotFn>(0x004FB440);

	bool IsJmp(DWORD site)
	{
		return *reinterpret_cast<const BYTE*>(site) == kJmp;
	}

	// The game, as UnitMessage.h asks for it. The indexes given to it are inside the unit array.
	struct Game
	{
		TAdynmemStruct* ta;

		unsigned Slots() const { return ta->BeginUnitsArray_p ? ta->UnitArraySlots : 0; }
		unsigned Types() const { return ta->UnitDef ? ta->UNITINFOCount : 0; }
		bool TypeHasScript(unsigned type) const { return ta->UnitDef[type].cobDataPtr != nullptr; }
		// The seat's control groups, made for each player as the level starts (0x4801B1).
		bool SeatIsTaken(unsigned index) const
		{
			const PlayerStruct* owner = Unit(index).Owner_PlayerPtr0;
			return owner && owner->SQUADS_p != 0;
		}
		unsigned MapWidth() const { return ta->FeatureMapSizeX > 0 ? ta->FeatureMapSizeX : 0; }
		unsigned MapHeight() const { return ta->FeatureMapSizeY > 0 ? ta->FeatureMapSizeY : 0; }
		bool OwnFeatureLayout() const { return !IsJmp(kFeatureCase); }

		const UnitStruct& Unit(unsigned index) const { return ta->BeginUnitsArray_p[index]; }
		bool IsAlive(unsigned index) const { return (Unit(index).UnitSelected & UnitAlive_State) != 0; }
		bool HasPiece(unsigned index, int piece) const { return UnitStateGuard::CarriesAt(Unit(index), piece); }
		bool HasMover(unsigned index) const { return Unit(index).Mover != nullptr; }
		bool MobileWithoutMover(unsigned index) const
		{
			return IsAlive(index) && !(Unit(index).UnitSelected & kStructure) && !HasMover(index);
		}

		// 0x455693..0x4556E7: a row without a controller has the id of nobody.
		bool HasPlayer(int id) const
		{
			if (id == UnitMessage::kNobody)
				return false;
			for (const PlayerStruct& player : ta->Players)
				if (player.My_PlayerType != 0 && player.DirectPlayID == id)
					return true;
			return false;
		}

		bool HasProjectiles() const { return ta->Projectiles != nullptr; }
		// With EXTRA_WEAPONS_ENABLE the receiver has the slots past the third too (ExtraWeaponFired messages).
		unsigned WeaponCount(unsigned index) const { return ExtraWeapons::Count(&Unit(index)); }
		const WeaponStruct* SlotWeapon(unsigned index, unsigned slot) const
		{
			const UnitWeaponSlot* const s = ExtraWeapons::Slot(&ta->BeginUnitsArray_p[index], slot);
			return s ? s->Weapon : nullptr;
		}
		bool HasWeapon(unsigned index, unsigned slot) const { return SlotWeapon(index, slot) != nullptr; }

		unsigned MessageWeaponMask(const BYTE* msg) const
		{
#if TDRAW_EXTENDED_WEAPON_IDS
			if (const WeaponStruct* weapon = WeaponFiredExt::PendingWeapon())
				return weapon->WeaponTypeMask;
#endif
			return ta->Weapons[msg[0x19]].WeaponTypeMask;
		}

		unsigned ShotMask(const BYTE* msg, unsigned index, unsigned slot) const
		{
			return IsJmp(kShotDispatch) ? SlotWeapon(index, slot)->WeaponTypeMask : MessageWeaponMask(msg);
		}

		bool BallisticIsSafe(const BYTE* msg, unsigned index, unsigned slot) const
		{
			const WeaponStruct* weapon = SlotWeapon(index, slot);
			const int speed = static_cast<int>(weapon->weaponvelocity);
			int horizontal = 0;
			int distance = 0;
			if (speed != 0 && (weapon->WeaponTypeMask & WTM_BurnBlow))
			{
				const unsigned pitch = UnitMessage::Word(msg, 0x1D);
				horizontal = MulCos(pitch, speed);
				if (horizontal == 0 && IsJmp(kBallisticPitch))
					horizontal = MulCos(pitch < 0x8000 ? 0x3FDF : 0xC060, speed);
				if (horizontal == -1)
				{
					// the engine subtracts in 32 bits (0x49CEEA, 0x49CEFA)
					const auto along = [msg](unsigned from, unsigned to)
					{
						return static_cast<int>(static_cast<unsigned>(UnitMessage::Dword(msg, from)) -
							static_cast<unsigned>(UnitMessage::Dword(msg, to)));
					};
					distance = static_cast<int>(static_cast<__int64>(Hypot(along(0x01, 0x0D), along(0x09, 0x15))));
				}
			}
			return UnitMessage::BallisticDivides(weapon->WeaponTypeMask, speed, horizontal, distance);
		}
	};

	const char* const kReasons[UnitMessage::ReasonCount] =
	{
		"", "no unit array", "unit index outside the array", "unit of a seat nobody has taken", "unit type outside the table or without a script",
		"more than four script arguments", "recipient not in the game", "feature outside the map",
		"carried at a piece the carrier does not have", "mobile unit without a mover", "a weapon slot the unit does not have", "no weapon", "ballistic shot without speed"
	};
	bool g_logged[UnitMessage::ReasonCount] = {};

	BOOL Verdict(UnitMessage::Reason reason, const BYTE* msg)
	{
		if (reason == UnitMessage::Safe)
			return TRUE;
		if (!g_logged[reason])
		{
			g_logged[reason] = true;
			IDDrawSurface::OutptFmtTxt("[UnitMessageGuard] dropped a message 0x%02X: %s (logged once)",
				msg[0], kReasons[reason]);
		}
		return FALSE;
	}

	// A harmless message, but a wrong one. It asks about units, so only once the indexes are known good.
	bool IsStrayCargoMessage(const BYTE* msg)
	{
		static bool logged = false;
		const char* by = LeaverCargoFix::Ignores(msg) ? "LeaverCargoFix" : NULL;
#if LUA_ENABLE
		if (!by && LuaUnits::Ignores(msg))
			by = "Units";
#endif
		if (!by)
			return false;
		if (!logged)
		{
			logged = true;
			IDDrawSurface::OutptFmtTxt("[%s] ignored another player's message 0x%02X about a unit and a carrier of ours (logged once)", by, msg[0]);
		}
		return true;
	}

	BOOL __stdcall MessageIsSafe(const BYTE* msg)
	{
		const Game game = { *TAmainStruct_PtrPtr };
		return Verdict(UnitMessage::CheckMessage(msg, game), msg) && !IsStrayCargoMessage(msg);
	}

	BOOL __stdcall CreateIsSafe(const BYTE* record)
	{
		const Game game = { *TAmainStruct_PtrPtr };
		return Verdict(UnitMessage::CheckCreate(record, game), record);
	}

	BOOL __stdcall ShotIsSafe(const BYTE* msg)
	{
		const Game game = { *TAmainStruct_PtrPtr };
		return Verdict(UnitMessage::CheckShot(msg, game), msg);
	}

	typedef void (__fastcall* MoverStepFn)(void* mover, int, UnitStruct* unit);    // __thiscall: the mover in ECX
	typedef void (__stdcall* UnitStepFn)(UnitStruct* unit);
	const MoverStepFn MoverStep = reinterpret_cast<MoverStepFn>(0x0043DD20);
	const UnitStepFn  UnitStep  = reinterpret_cast<UnitStepFn>(0x0048A870);

	// 0x48BA28..0x48BA5D, what 0x2C does after its list: every unit of the sender's block steps. A list
	// that is given up must not cost them that.
	void __stdcall StepBlock(const PlayerStruct* player)
	{
		for (UnitStruct* unit = player->Units; unit <= player->UnitsAry_End; ++unit)
		{
			if ((unit->UnitSelected & UnitAlive_State) && unit->Mover)
			{
				MoverStep(unit->Mover, 0, unit);
				UnitStep(unit);
			}
		}
	}

	const DWORD g_dispatchResume    = 0x00454864u;    // cmp eax,2Ah
	const DWORD g_dispatchDone      = 0x00455F50u;    // every case's exit: the next message
	const DWORD kCreate             = 0x004861D0u;
	DWORD g_create                  = kCreate;        // CreateThrough
	const DWORD g_listDone          = 0x0048BAC8u;    // 0x48B920's exit
	const DWORD g_statusDone        = 0x0048B435u;    // 0x48B3F0's exit
	const DWORD g_shotResume        = 0x0049D277u;    // xor edx,edx
	const DWORD g_projectileCompare = 0x0049D402u;    // cmp [edx+0A8h],bx
	const DWORD g_projectileNext    = 0x0049D40Fu;    // reloads ebx and goes to the next projectile
	const DWORD g_killerPlayer      = 0x00486CDAu;    // cmp byte ptr [ecx+73h],2
	const DWORD g_killerCredit      = 0x00486D18u;    // the credit of a unit whose player is no AI

	// Replaces 0x45485F mov al,[ecx] / add eax,-2. ECX = the message, EAX = 0.
	__declspec(naked) void DispatchStub()
	{
		__asm
		{
			push  ecx
			push  edx
			push  ecx
			call  MessageIsSafe
			pop   edx
			pop   ecx
			test  eax, eax
			jz    drop
			xor   eax, eax
			mov   al, [ecx]
			add   eax, -2
			jmp   dword ptr [g_dispatchResume]
		drop:
			jmp   dword ptr [g_dispatchDone]
		}
	}

	// Called in place of 0x4861D0 by 0x2C's list of moved units (0x48BA00). The entry after a unit that is
	// not created can't be read, since the unit's mover reads it: the rest of the message goes with it,
	// and the step after the list is made here. EDI = the sender's player. The jmp to the create leaves
	// the return address UnitIdentity looks for.
	__declspec(naked) void CreateFromListStub()
	{
		__asm
		{
			push  dword ptr [esp + 8]
			call  CreateIsSafe
			test  eax, eax
			jz    drop
			jmp   dword ptr [g_create]
		drop:
			add   esp, 12                                // the return address and the two arguments
			push  edi
			call  StepBlock
			jmp   dword ptr [g_listDone]
		}
	}

	// The same for 0x2C's last entry, one unit's whole state (0x48B497): nothing follows it.
	__declspec(naked) void CreateFromStatusStub()
	{
		__asm
		{
			push  dword ptr [esp + 8]
			call  CreateIsSafe
			test  eax, eax
			jz    drop
			jmp   dword ptr [g_create]
		drop:
			add   esp, 12
			jmp   dword ptr [g_statusDone]
		}
	}

	// Replaces 0x49D270 sub esp,10h / mov eax,[esp+18h], the entry of the receiver of shots: from the
	// dispatcher's case 0x0D and from WeaponFiredExt.
	__declspec(naked) void ShotStub()
	{
		__asm
		{
			push  dword ptr [esp + 8]
			call  ShotIsSafe
			test  eax, eax
			jz    drop
			sub   esp, 0x10
			mov   eax, [esp + 0x18]
			jmp   dword ptr [g_shotResume]
		drop:
			ret   8
		}
	}

	// Replaces 0x49D3FA mov edx,[ecx+26h] / mov bx,[esp+18h]: an interceptor's shot looks for the
	// projectile it is aimed at by its shooter, and a map's weapon has none.
	__declspec(naked) void InterceptedStub()
	{
		__asm
		{
			mov   edx, [ecx + 0x26]
			mov   bx, [esp + 0x18]
			test  edx, edx
			jz    next
			jmp   dword ptr [g_projectileCompare]
		next:
			jmp   dword ptr [g_projectileNext]
		}
	}

	// Replaces 0x486CCF mov ecx,[eax+0ECh] / cmp dword ptr [ecx],0 / je 486D18h: a death of cause 5 credits
	// the killer, and less to an AI player's. A slot that has not held a unit yet has no player there
	// (0x401070 sets it at the create). EAX = the killer; the credit is on the FPU stack, and
	// 0x486D18 takes it off.
	__declspec(naked) void KillerStub()
	{
		__asm
		{
			mov   ecx, [eax + 0xEC]
			test  ecx, ecx
			jz    credit
			cmp   dword ptr [ecx], 0
			je    credit
			jmp   dword ptr [g_killerPlayer]
		credit:
			jmp   dword ptr [g_killerCredit]
		}
	}

	struct Splice
	{
		DWORD       site;
		DWORD       length;      // whole instructions, replaced by a jmp
		const BYTE* stock;       // the bytes from site
		DWORD       checked;     // how many of them: the splice, and what its stub counts on after it
		void      (*stub)();
		std::unique_ptr<SingleHook> hook;
	};

	const BYTE kDispatchStock[] = { 0x8A, 0x01, 0x83, 0xC0, 0xFE, 0x83, 0xF8, 0x2A, 0x0F, 0x87, 0xE3, 0x16, 0x00, 0x00 };
	const BYTE kShotStock[] = { 0x83, 0xEC, 0x10, 0x8B, 0x44, 0x24, 0x18, 0x33, 0xD2, 0x53, 0x55, 0x8A, 0x50, 0x19 };
	const BYTE kInterceptedStock[] = {
		0x8B, 0x51, 0x26, 0x66, 0x8B, 0x5C, 0x24, 0x18, 0x66, 0x39, 0x9A, 0xA8, 0x00, 0x00, 0x00, 0x0F,
		0x84, 0x58, 0x01, 0x00, 0x00, 0x8B, 0x1D, 0xE8, 0x1D, 0x51, 0x00,
	};
	const BYTE kKillerStock[] = {
		0x8B, 0x88, 0xEC, 0x00, 0x00, 0x00, 0x83, 0x39, 0x00, 0x74, 0x3E, 0x80, 0x79, 0x73, 0x02, 0x75, 0x38,
	};
	const BYTE kListDoneStock[]   = { 0x5F, 0x5E, 0x5D, 0x5B, 0x83, 0xC4, 0x24, 0xC2, 0x08, 0x00 };
	const BYTE kStatusDoneStock[] = { 0x5F, 0x5E, 0x5D, 0x5B, 0x83, 0xC4, 0x20, 0xC2, 0x08, 0x00 };

	Splice g_splices[] =
	{
		{ 0x0045485Fu, 5,  kDispatchStock,    sizeof(kDispatchStock),    &DispatchStub },
		{ 0x0049D270u, 7,  kShotStock,        sizeof(kShotStock),        &ShotStub },
		{ 0x0049D3FAu, 8,  kInterceptedStock, sizeof(kInterceptedStock), &InterceptedStub },
		{ 0x00486CCFu, 11, kKillerStock,      sizeof(kKillerStock),      &KillerStub },
	};

	struct CreateCall
	{
		DWORD       site;
		DWORD       exit;        // where its stub leaves the function
		const BYTE* exitStock;
		void      (*stub)();
		BYTE        rel[4];
		std::unique_ptr<SingleHook> hook;
	};

	CreateCall g_creates[] =
	{
		{ 0x0048BA00u, 0x0048BAC8u, kListDoneStock,   &CreateFromListStub },
		{ 0x0048B497u, 0x0048B435u, kStatusDoneStock, &CreateFromStatusStub },
	};

	bool g_installed = false;

	bool Holds(DWORD site, const BYTE* stock, DWORD length)
	{
		return std::memcmp(reinterpret_cast<const void*>(site), stock, length) == 0;
	}

	bool Place(Splice& splice)
	{
		if (!Holds(splice.site, splice.stock, splice.checked))
			return false;
		if (StockCode::Jump(splice.hook, splice.site, splice.length, splice.stub))
			return true;
		splice.hook.reset();
		return false;
	}

	bool Place(CreateCall& create)
	{
		if (!StockCode::CallsTo(create.site, kCreate) || !Holds(create.exit, create.exitStock, sizeof(kListDoneStock)))
			return false;
		if (StockCode::Redirect(create.hook, create.rel, create.site, reinterpret_cast<const void*>(create.stub)))
			return true;
		create.hook.reset();
		return false;
	}
}

namespace UnitMessageGuard
{
	void Install()
	{
		if (g_installed)
			return;
		g_installed = true;

		unsigned placed = 0;
		for (Splice& splice : g_splices)
		{
			if (Place(splice))
				++placed;
			else
				IDDrawSurface::OutptFmtTxt("[UnitMessageGuard] DISABLED at 0x%08X: unexpected TotalA.exe bytes", splice.site);
		}
		for (CreateCall& create : g_creates)
		{
			if (Place(create))
				++placed;
			else
				IDDrawSurface::OutptFmtTxt("[UnitMessageGuard] DISABLED at 0x%08X: unexpected TotalA.exe bytes", create.site);
		}
		IDDrawSurface::OutptFmtTxt("[UnitMessageGuard] installed: %u of 6 sites", placed);
	}

	void CreateThrough(void (*create)()) { g_create = create ? reinterpret_cast<DWORD>(create) : kCreate; }

	void Shutdown()
	{
		for (Splice& splice : g_splices)
			splice.hook.reset();
		for (CreateCall& create : g_creates)
			create.hook.reset();
		g_installed = false;
	}
}
