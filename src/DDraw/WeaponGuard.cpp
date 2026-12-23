#include "config.h"

#if TDF_GUARD_ENABLE

#include "WeaponGuard.h"

#include <cstring>
#include <vector>

#include "SitePatches.h"
#include "TdfParse.h"
#include "WeaponIdOverflow.h"
#include "iddrawsurface.h"
#include "tafunctions.h"
#include "tamem.h"

namespace
{
	const StockRange kRelied[] = {
		{ 0x0042E3C9u, 0x026u, 0x9E977F3Cu, "the loop over a weapon file" },
		{ 0x0042EC76u, 0x256u, 0x8BDF0C66u, "the reading of a weapon's model and explosions" },
		{ 0x0042F340u, 0x053u, 0x16C25D4Du, "the sharing of a weapon's model" },
		{ 0x00429700u, 0x14Eu, 0xEBEEAFEFu, "the opening of an animation file" },
		{ 0x004B8D40u, 0x055u, 0xDD8B31D0u, "the search of an animation file" },
		{ 0x0049BF42u, 0x010u, 0x14E39634u, "the drawing of a projectile" },
		{ 0x0049C052u, 0x028u, 0xF2B8544Cu, "the end of a projectile's drawing" },
		{ 0x0049B8A3u, 0x01Cu, 0xB935EEA3u, "the life of a projectile without a timer" },
		{ 0x0049CE5Fu, 0x012u, 0x1970118Fu, "the flight of a ballistic weapon" },
		{ 0x0049CF13u, 0x02Bu, 0x1111B03Fu, "the life of a ballistic weapon" },
		{ 0x0049A75Du, 0x091u, 0xCBDF3610u, "the interception of a projectile" },
#if !BUILD_WEAPON_SLOT_GUARD_ENABLE
		{ 0x00439D55u, 0x01Au, 0x04C41D93u, "the progress of a stockpiled weapon" },
#endif
	};

	typedef void (__stdcall *LoadFn)(TdfParse::Section* weapon);
	typedef void (__stdcall *ExplodeFn)(void* projectile, int);
	typedef BYTE* (__stdcall *FindFn)(const void* file, const char* animation);
	const LoadFn EngineLoad = reinterpret_cast<LoadFn>(0x0042E440u);
	const FindFn EngineFind = reinterpret_cast<FindFn>(0x004B8D40u);
	const ExplodeFn EngineExplode = reinterpret_cast<ExplodeFn>(0x00499EB0u);

	static_assert(offsetof(WeaponStruct, WeaponName) == 0 && sizeof(WeaponStruct) == 0x115, "the engine's weapon");

	// How many weapons there can be.
	int MostWeapons()
	{
#if TDRAW_EXTENDED_WEAPON_IDS
		return WeaponIdOverflow::kMaxCapacity;
#else
		// The recorder's WeaponsIDPatch, off by default, has the loader use a table of its own, of 4096
		// (WeaponsExpand.pas): the loader's operand is then no longer the game's.
		return *reinterpret_cast<const DWORD*>(0x0042E46Au) == 0x00511DE8u ? 256 : 4096;
#endif
	}
	const size_t kName = sizeof(WeaponStruct::WeaponName);
	const int kModel = sizeof(WeaponStruct::ModelName);
	const int kAnimationFile = 0x44;           // a file's name in the table of those open (0x4297D1)

	SitePatches g_patches;
	const char* g_loading = "";                // the weapon being read, for the log

	// ---- reading ----

	void __stdcall Load(TdfParse::Section* weapon)
	{
		const int id = TdfGetInt(weapon, "ID", -1), most = MostWeapons() - 1;
		if (id < 0 || id > most)
		{
			IDDrawSurface::OutptFmtTxt("[WeaponGuard] the weapon %.100s is left out: its ID, %d, is not between 0 and %d",
				weapon->name, id, most);
			return;
		}
		// The engine copies the name whole (0x42E49D), then the description over its byte 0x20 on (0x42E4AB),
		// "" when there is no name= key. So it keeps 32 characters, ended by an empty description; a longer
		// name runs past the description from 96 characters and past the 0x115-byte slot from 277. Cut to
		// 32 it keeps what it kept before, and a longer name matches none of the units' (0x49E5B0 compares
		// it whole), cut or not.
		char* const name = weapon->name;
		char cut[kName + 1];
		if (std::strlen(name) > kName)
		{
			IDDrawSurface::OutptFmtTxt("[WeaponGuard] a weapon's name is longer than %u characters, and cut: %.100s",
				static_cast<unsigned>(kName), name);
			strncpy_s(cut, name, _TRUNCATE);
			weapon->name = cut;
		}
		g_loading = weapon->name;
		EngineLoad(weapon);
		g_loading = "";
		weapon->name = name;
	}

	int GetFitting(const TdfParse::Section* in, char* out, const char* key, int size, const char* none, int room)
	{
		const int found = TdfGetText(in, out, key, size, none);
		if (!found || static_cast<int>(std::strlen(out)) < room)
			return found;
		IDDrawSurface::OutptFmtTxt("[WeaponGuard] the weapon %.32s goes without its %s: its name is longer than %d characters",
			g_loading, key, room - 1);
		*out = 0;
		return 0;
	}
	int __fastcall GetModel(const TdfParse::Section* in, int, char* out, const char* key, int size, const char* none)
	{
		const int found = GetFitting(in, out, key, size, none, kModel);
		return *out ? found : 0;               // an empty name is a file's for weapon 0 alone (0x42ECA6)
	}
	int __fastcall GetAnimationFile(const TdfParse::Section* in, int, char* out, const char* key, int size, const char* none)
	{
		return GetFitting(in, out, key, size, none, kAnimationFile);
	}

	// The engine keeps the model by the ID's low byte (0x42ED50): for an ID above 255, TADR's own, that
	// is weapon 255. Here it is the weapon's own record, which for the others is the same one.
	void __stdcall SetModel(WeaponStruct* weapon, int model, const char* name)
	{
		weapon->ModelDebris = model;
		strcpy_s(weapon->ModelName, name);
	}
	const DWORD g_modelSet = 0x0042EDA1u;
	__declspec(naked) void SetModelStub()      // for 0x42ED4C: ebp the weapon, esi the model
	{
		__asm
		{
			lea   eax, [esp + 0x40]
			push  eax
			push  esi
			push  ebp
			call  SetModel
			jmp   dword ptr [g_modelSet]
		}
	}

	// One that another weapon has read already, also into the weapon's own record.
	void __stdcall ShareModel(WeaponStruct* weapon, DWORD with)
	{
		weapon->ModelDebris = (*TAmainStruct_PtrPtr)->Weapons[with & 0xFF].ModelDebris;
		weapon->ModelName[0] = 0;
	}
	__declspec(naked) void ShareModelStub()    // for 0x42F340: ebp the weapon, esi the other's ID
	{
		__asm
		{
			push  esi
			push  ebp
			call  ShareModel
			jmp   dword ptr [g_modelSet]
		}
	}

	// For the searches of an explosion in its file, with the byte the engine then clears in what it found:
	// one the file does not have is null.
	BYTE* __stdcall FindExplosion(const void* file, const char* animation)
	{
		BYTE* const found = EngineFind(file, animation);
		if (found)
			found[2] = 0;
		else
			IDDrawSurface::OutptFmtTxt("[WeaponGuard] the weapon %.32s goes without the explosion %.64s: its file does not have it",
				g_loading, animation);
		return found;
	}

	// ---- in play ----

	// A projectile drawn by its model (1, 3 and 6) and without one, or by the part of its time that has
	// passed (5) and without a time, is not drawn. For 0x49BF44: ebx the weapon.
	static_assert(offsetof(WeaponStruct, RenderType) == 0x10C && offsetof(WeaponStruct, ModelDebris) == 0x74
		&& offsetof(WeaponStruct, weapontimer) == 0xE6, "DrawStub's");
	const DWORD g_draw = 0x0049BF4Au, g_drawn = 0x0049C052u;
	__declspec(naked) void DrawStub()
	{
		__asm
		{
			mov   al, [ebx + 0x10C]
			cmp   al, 1
			je    model
			cmp   al, 3
			je    model
			cmp   al, 6
			je    model
			cmp   al, 5
			je    timed
		draw:
			jmp   dword ptr [g_draw]
		model:
			cmp   dword ptr [ebx + 0x74], 0
			jne   draw
			jmp   dword ptr [g_drawn]
		timed:
			cmp   word ptr [ebx + 0xE6], 0
			jne   draw
			jmp   dword ptr [g_drawn]
		}
	}

	// range / speed, for a projectile with no timer: one without speed has no life. For 0x49B8B3: edx:eax
	// the range, ecx the game, ebp the projectile: the speed is the dword that starts at its YTurn.
	static_assert(offsetof(ProjectileStruct, YTurn) == 0x3A && offsetof(TAdynmemStruct, GameTime) == 0x38A47, "LifeStub's");
	const DWORD g_lifeSet = 0x0049B8BCu;
	__declspec(naked) void LifeStub()
	{
		__asm
		{
			cmp   dword ptr [ebp + 0x3A], 0
			je    still
			div   dword ptr [ebp + 0x3A]
			jmp   add_now
		still:
			xor   eax, eax
		add_now:
			add   eax, [ecx + 0x38A47]
			jmp   dword ptr [g_lifeSet]
		}
	}

	// distance / weaponvelocity, for a ballistic weapon. For 0x49CE68.
	const DWORD g_flightSet = 0x0049CE6Du;
	__declspec(naked) void FlightStub()
	{
		__asm
		{
			xor   edx, edx
			test  ecx, ecx
			jz    still
			div   ecx
			jmp   divided
		still:
			xor   eax, eax
		divided:
			push  ecx
			jmp   dword ptr [g_flightSet]
		}
	}

	// distance / horizontal speed, for a ballistic weapon with burnblow: one that does not advance lasts
	// as long as one without burnblow. For 0x49CF18.
	static_assert(offsetof(UnitWeaponSlot, Weapon) == 0x0C, "BurnblowStub's");   // esi, the slot
	const DWORD g_ballisticSet = 0x0049CF21u, g_ballisticTimer = 0x0049CF29u;
	__declspec(naked) void BurnblowStub()
	{
		__asm
		{
			test  ebp, ebp
			jz    still
			cdq
			idiv  ebp
			mov   edx, dword ptr ds:[0x511DE8]
			jmp   dword ptr [g_ballisticSet]
		still:
			mov   eax, [esi + 0x0C]
			jmp   dword ptr [g_ballisticTimer]
		}
	}

	// An interceptor's explosion explodes the projectiles near it, whose explosions, when they are
	// interceptors too, do the same. With noexplode the engine does not mark the ones it has done, so two
	// near each other never end. One met again inside its own explosion is that: from there on, each
	// explodes once. A chain the stack cannot hold ends there.
	std::vector<void*> g_exploding, g_exploded;
	bool g_endless;
	bool StackLeft()
	{
		const BYTE here = 0;
		const BYTE* const bottom = *reinterpret_cast<const BYTE* const*>(reinterpret_cast<const BYTE*>(NtCurrentTeb()) + 0xE0C);
		return &here - bottom > 0x10000;       // DeallocationStack
	}
	bool Has(const std::vector<void*>& in, void* what)
	{
		for (void* const p : in)
			if (p == what)
				return true;
		return false;
	}
	void __stdcall Intercept(void* projectile, int unused)
	{
		if (g_exploding.empty())
		{
			g_exploded.clear();
			g_endless = false;
		}
		if (!g_endless && Has(g_exploding, projectile))
		{
			g_endless = true;
			IDDrawSurface::OutptFmtTxt("[WeaponGuard] interceptors that explode each other without end are stopped");
		}
		if ((g_endless && Has(g_exploded, projectile)) || !StackLeft())
			return;
		g_exploding.push_back(projectile);
		g_exploded.push_back(projectile);
		EngineExplode(projectile, unused);
		g_exploding.pop_back();
	}

	// Who fired the interceptor, told to the other players: a map's own weapon has no one. For 0x49A792,
	// with an argument of the call it skips on the stack.
	static_assert(offsetof(ProjectileStruct, AttackerUnitPtr) == 0x52, "TellStub's");
	const DWORD g_tell = 0x0049A799u, g_told = 0x0049A7EEu;
	__declspec(naked) void TellStub()
	{
		__asm
		{
			mov   edx, [esi + 0x52]
			mov   [esp + 0x65], al
			test  edx, edx
			jz    nobody
			jmp   dword ptr [g_tell]
		nobody:
			add   esp, 4
			jmp   dword ptr [g_told]
		}
	}

#if !BUILD_WEAPON_SLOT_GUARD_ENABLE
	// The progress shown of a stockpiled weapon, by its reload time. For 0x439D64.
	__declspec(naked) void ProgressStub()
	{
		__asm
		{
			cdq
			test  esi, esi
			jz    none
			idiv  esi
			pop   esi
			ret   4
		none:
			xor   eax, eax
			pop   esi
			ret   4
		}
	}
#endif
}

namespace WeaponGuard
{
	void Install()
	{
		if (!g_patches.Ready("[WeaponGuard]", kRelied, "a damaged weapon"))
			return;
		g_patches.Call(0x0042E3E7u, &Load);
		g_patches.Call(0x0042EC8Cu, &GetModel);
		g_patches.Call(0x0042EDBFu, &GetAnimationFile);
		g_patches.Call(0x0042EE36u, &GetAnimationFile);
		g_patches.Call(0x0042EE85u, &GetAnimationFile);
		g_patches.Jump(0x0042ED4Cu, &SetModelStub);
		g_patches.Jump(0x0042F340u, &ShareModelStub);
		g_patches.Call(0x0042EDFAu, &FindExplosion, 9);       // and mov byte ptr [eax+2], 0
		g_patches.Call(0x0042EEC0u, &FindExplosion, 9);       // the one on water or lava
		g_patches.Jump(0x0049BF44u, &DrawStub);
		g_patches.Jump(0x0049B8B3u, &LifeStub);
		g_patches.Jump(0x0049CE68u, &FlightStub);
		g_patches.Jump(0x0049CF18u, &BurnblowStub);
		g_patches.Call(0x0049A764u, &Intercept);
		g_patches.Jump(0x0049A792u, &TellStub);
#if !BUILD_WEAPON_SLOT_GUARD_ENABLE
		g_patches.Jump(0x00439D64u, &ProgressStub);
#endif
		if (!g_patches.Placed("[WeaponGuard]"))
			return;
		IDDrawSurface::OutptFmtTxt("[WeaponGuard] installed: a damaged weapon is left out or does no harm (0x42E440)");
	}

	void Shutdown() { g_patches.Remove(); }
}

#endif
