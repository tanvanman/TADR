#include "LuaExtensions.h"

#if LUA_UNIT_SCRIPTS_ENABLE

#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>

#include "AlliedProjectileCollision.h"
#include "LuaUnits.h"
#include "StockCode.h"
#include "hook/hook.h"
#include "iddrawsurface.h"
#include "tamem.h"
#include "tafunctions.h"

namespace
{
	const int UNIT_IDS = 65536;

	//   0x49BD88  the projectile tick's call of the collision test 0x49B090(weapon, projectile).
	//             OffMapAircraft has it already: the call goes on to where it went.
	//   0x49A664  area damage 0x49A120(projectile, point), past its walk of the squares: ebp its frame,
	//             [esp+0x98] how many units it hurt and [esp+0xA0] the first 20 of them.
	//   0x47CD31  the stamp 0x47CC30(unit), past its re-file of the list by region: the unit's squares are
	//             next. esi the unit; 0x47D069 its return. It asks nothing about a carrier, so a turret
	//             that stands out from its hull has the squares there, and what is over them is a hit on it.
	//   0x47D0E0  the unit's squares given up: (unit)
	//   0x499EB0  a projectile hits: (projectile, unit)      0x499CD0  its damage: (projectile, unit, part)
	//   0x4815A0  the map square of a point, null off the map
	const DWORD VA_COLLISION_CALL = 0x0049BD88u, VA_BLAST_WALKED = 0x0049A664u, VA_STAMP = 0x0047CD31u, VA_STAMP_DONE = 0x0047D069u;
	const BYTE kBlastWalked[] = { 0x8B, 0x45, 0x08, 0x8B, 0x08 };
	const BYTE kStamp[] = { 0x0F, 0xBF, 0x56, 0x78, 0x8B, 0x85, 0x33, 0x42, 0x01, 0x00 };
	typedef void (__stdcall *ClearFn)(UnitStruct* unit);
	typedef void (__stdcall *CollisionFn)(WeaponStruct* weapon, ProjectileStruct* shot);
	typedef void (__stdcall *HitFn)(ProjectileStruct* shot, UnitStruct* unit);
	typedef int (__stdcall *DamageFn)(ProjectileStruct* shot, UnitStruct* unit, float part);
	typedef FeatureStruct* (__stdcall *SquareFn)(const int* at);
	const ClearFn Clear = reinterpret_cast<ClearFn>(0x0047D0E0u);
	const HitFn Hit = reinterpret_cast<HitFn>(0x00499EB0u);
	const DamageFn Damage = reinterpret_cast<DamageFn>(0x00499CD0u);
	const SquareFn SquareOf = reinterpret_cast<SquareFn>(0x004815A0u);

	std::unique_ptr<SingleHook> s_collisionHook;
	std::unique_ptr<InlineSingleHook> s_blastHook, s_stampHook;
	BYTE s_collisionRel[4];
	CollisionFn s_collision;            // where the call went before

	uint16_t s_hosts[UNIT_IDS];         // the units with something on a hardpoint
	int s_hostCount;
	uint16_t s_hostAt[UNIT_IDS];        // a unit's number -> its place in the list, from 1

	UnitStruct* UnitAt(int id)
	{
		const TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
		UnitStruct* unit = ta && ta->BeginUnitsArray_p && id > 0 && (unsigned)id < ta->UnitArraySlots ? &ta->BeginUnitsArray_p[id] : NULL;
		return unit && (unit->UnitSelected & UnitAlive_State) && unit->UnitType ? unit : NULL;
	}

	void Drop(int id)
	{
		const int at = s_hostAt[id];
		if (!at)
			return;
		const uint16_t last = s_hosts[--s_hostCount];
		s_hosts[at - 1] = last;
		s_hostAt[last] = (uint16_t)at;
		s_hostAt[id] = 0;
	}

	const int* PlaceOf(const UnitStruct* unit) { return reinterpret_cast<const int*>(reinterpret_cast<const BYTE*>(unit) + 0x6A); }
	// The type's box about its place: the least x, y and z, then the greatest.
	const int* BoxOf(const UnitStruct* unit) { return reinterpret_cast<const int*>(reinterpret_cast<const BYTE*>(unit->UnitType) + 0x15E); }
	const int* PlaceOf(const ProjectileStruct* shot) { return reinterpret_cast<const int*>(reinterpret_cast<const BYTE*>(shot) + 4); }
	const int* SpeedOf(const ProjectileStruct* shot) { return &shot->XSpeed; }
	UnitStruct* TargetOf(const ProjectileStruct* shot) { return *reinterpret_cast<UnitStruct* const*>(reinterpret_cast<const BYTE*>(shot) + 0x4E); }

	// How far along its last step, 0 to 1, the shot entered the unit's box; below 0: it did not. The
	// engine asks only where the shot is now, which is enough for a unit as wide as a map square or
	// more: a turret is less than some shots go in a tick.
	double Entered(const ProjectileStruct* shot, const UnitStruct* unit)
	{
		const int *at = PlaceOf(shot), *speed = SpeedOf(shot), *place = PlaceOf(unit), *box = BoxOf(unit);
		double in = 0, out = 1;
		for (int i = 0; i < 3; i++)
		{
			const double step = speed[i], from = (double)at[i] - step, low = (double)place[i] + box[i], high = (double)place[i] + box[i + 3];
			if (step == 0)
			{
				if (from < low || from > high)
					return -1;
				continue;
			}
			const double a = (low - from) / step, b = (high - from) / step;
			in = max(in, min(a, b));
			out = min(out, max(a, b));
		}
		return in <= out ? in : -1;
	}

	// The next extension after `c` on the host, finished or not; null first, null past the last.
	UnitStruct* Next(const UnitStruct* host, UnitStruct* c)
	{
		for (c = c ? c->pNextUnitInSortBucket : host->FirstTransportedUnit_p; c; c = c->pNextUnitInSortBucket)
			if (c->UnitType && (c->UnitSelected & UnitAlive_State) && LuaUnits::Extension(c))
				return c;
		return NULL;
	}

	bool Targetable(const UnitStruct* unit) { return LuaUnits::Extension(unit) == LuaUnits::EXTENSION_TARGETABLE; }

	// The targetable extension the shot was fired at: the target it carries, or what a slot of its
	// shooter with this weapon aims at.
	UnitStruct* AimedAt(const ProjectileStruct* shot)
	{
		UnitStruct* target = TargetOf(shot);
		if (!target && shot->AttackerUnitPtr)
			target = UnitAt(LuaUnits::AimsAt(shot->AttackerUnitPtr, shot->Weapon));
		return target && target->TransporterUnit_p && Targetable(target) ? target : NULL;
	}

	// The engine's test hits any unit whose square the shot is over and whose top it is under, so a
	// hull takes every shot fired at a turret in its middle. A shot fired at a targetable extension
	// passes over its host until it is past the extension.
	void Collide(WeaponStruct* weapon, ProjectileStruct* shot)
	{
		const UnitStruct* target = AimedAt(shot);
		const UnitStruct* host = target ? target->TransporterUnit_p : NULL;
		if (host)
		{
			const int *at = PlaceOf(shot), *speed = SpeedOf(shot), *place = PlaceOf(target);
			double ahead = 0;
			for (int i = 0; i < 3; i++)
				ahead += ((double)place[i] - at[i]) * speed[i];
			if (ahead <= 0)
				host = NULL;
		}
		FeatureStruct* square = host ? SquareOf(PlaceOf(shot)) : NULL;
		if (!square)
			return s_collision(weapon, shot);
		unsigned short* const slots = reinterpret_cast<unsigned short*>(square);        // who is on the ground there, who in the air
		unsigned short was[2];
		for (int i = 0; i < 2; i++)
		{
			const UnitStruct* there = UnitAt(slots[i]);
			was[i] = there && there == host ? slots[i] : 0;
			if (was[i])
				slots[i] = 0;
		}
		s_collision(weapon, shot);
		for (int i = 0; i < 2; i++)
			if (was[i] && !slots[i] && UnitAt(was[i]))
				slots[i] = was[i];
	}

	void __stdcall Collision(WeaponStruct* weapon, ProjectileStruct* shot)
	{
		if (!s_hostCount || !shot || !shot->Weapon)
			return s_collision(weapon, shot);
		// An extension has no squares: its box decides. One that is not targetable is a part of its host.
		UnitStruct* first = NULL;
		double soonest = 2;
		for (int n = 0; n < s_hostCount; n++)
		{
			UnitStruct* host = UnitAt(s_hosts[n]);
			for (UnitStruct* c = host ? Next(host, NULL) : NULL; c; c = Next(host, c))
			{
				if (AlliedProjectileCollision::ShouldPassThrough(shot, c))
					break;                  // its owner is its host's
				const double when = Entered(shot, c);
				if (when >= 0 && when < soonest)
				{
					soonest = when;
					first = Targetable(c) ? c : host;
				}
			}
		}
		if (first)
			Hit(shot, first);
		else
			Collide(weapon, shot);
	}

	// The part of a blast's damage that reaches the unit, as the engine has it (0x49A2AA..0x49A3E0):
	// by the distance from the point to the unit's box. Below 0: none.
	float PartOf(const WeaponStruct* weapon, const int* at, const UnitStruct* unit)
	{
		const BYTE* w = reinterpret_cast<const BYTE*>(weapon);
		const int radius = *reinterpret_cast<const uint16_t*>(w + 0xD6) >> 1;
		const float edge = *reinterpret_cast<const float*>(w + 0xD8);
		const int *place = PlaceOf(unit), *box = BoxOf(unit);
		double sum = 0;
		for (int i = 0; i < 3; i++)
		{
			const double low = (double)place[i] + box[i], high = (double)place[i] + box[i + 3];
			const double off = at[i] < low ? low - at[i] : at[i] > high ? at[i] - high : 0;
			sum += off * off;
		}
		const double far_ = std::sqrt(sum) / 65536.0;
		if (far_ >= radius)
			return -1;
		const int distance = (int)far_;
		const float in = (float)distance / radius - 1.0f;
		return distance ? edge + (1.0f - edge) * in * in : 1.0f;
	}

	int __stdcall StampRouter(PInlineX86StackBuffer regs)
	{
		if (!LuaUnits::Extension(reinterpret_cast<const UnitStruct*>(regs->Esi)))
			return 0;
		regs->rtnAddr_Pvoid = reinterpret_cast<LPVOID>(VA_STAMP_DONE);
		return X86STRACKBUFFERCHANGE;
	}

	// The unit has a square of the map.
	bool Stamped(const UnitStruct* unit)
	{
		const TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
		for (int z = unit->YGridPos; z < unit->YGridPos + unit->SizeFootZ; z++)
			for (int x = unit->XGridPos; x < unit->XGridPos + unit->SizeFootX; x++)
			{
				if (x < 0 || z < 0 || x >= ta->FeatureMapSizeX || z >= ta->FeatureMapSizeY)
					continue;
				const unsigned short* there = reinterpret_cast<const unsigned short*>(&ta->FeatureMap[z * ta->FeatureMapSizeX + x]);
				if (there[0] == (uint16_t)unit->UnitInGameIndex || there[1] == (uint16_t)unit->UnitInGameIndex)
					return true;
			}
		return false;
	}

	int __stdcall BlastRouter(PInlineX86StackBuffer regs)
	{
		if (!s_hostCount)
			return 0;
		ProjectileStruct* shot = *reinterpret_cast<ProjectileStruct**>(regs->Ebp + 8);
		const int* at = *reinterpret_cast<const int**>(regs->Ebp + 0xC);
		const int hurt = min(*reinterpret_cast<const int*>(regs->Esp + 0x98), 20);
		UnitStruct* const* units = reinterpret_cast<UnitStruct* const*>(regs->Esp + 0xA0);
		if (!shot || !shot->Weapon || !at)
			return 0;
		const int point[3] = { at[0], at[1], at[2] };
		for (int n = s_hostCount - 1; n >= 0; n--)
		{
			const UnitStruct* host = n < s_hostCount ? UnitAt(s_hosts[n]) : NULL;
			for (UnitStruct* c = host ? Next(host, NULL) : NULL; c; c = Next(host, c))
			{
				bool had = c == shot->AttackerUnitPtr || !Targetable(c);
				for (int i = 0; i < hurt && !had; i++)
					had = units[i] == c;
				const float part = had ? -1.0f : PartOf(shot->Weapon, point, c);
				if (part >= 0)
					Damage(shot, c, part);
			}
		}
		return 0;
	}
}

void LuaExtensions::Host(const UnitStruct* unit, bool has)
{
	const int id = (uint16_t)unit->UnitInGameIndex;
	UnitStruct* c = has ? Next(unit, NULL) : NULL;
	if (!c)
		return Drop(id);
	for (; c && s_stampHook; c = Next(unit, c))
		if (Stamped(c))                     // since before it was on the hardpoint
			Clear(c);
	if (s_hostAt[id] || s_hostCount >= UNIT_IDS - 1)
		return;
	s_hosts[s_hostCount++] = (uint16_t)id;
	s_hostAt[id] = (uint16_t)s_hostCount;
}

void LuaExtensions::Install()
{
	s_hostCount = 0;
	memset(s_hostAt, 0, sizeof s_hostAt);
	const BYTE* call = reinterpret_cast<const BYTE*>(VA_COLLISION_CALL);
	if (call[0] != 0xE8 || memcmp(reinterpret_cast<const void*>(VA_BLAST_WALKED), kBlastWalked, sizeof kBlastWalked)
		|| memcmp(reinterpret_cast<const void*>(VA_STAMP), kStamp, sizeof kStamp))
	{
		IDDrawSurface::OutptFmtTxt("[Units] the engine's code at 0x%X, 0x%X or 0x%X is not the stock one: an extension is hit as any unit that is carried",
			VA_COLLISION_CALL, VA_BLAST_WALKED, VA_STAMP);
		return;
	}
	s_collision = reinterpret_cast<CollisionFn>(VA_COLLISION_CALL + 5 + *reinterpret_cast<const LONG*>(call + 1));
	StockCode::Redirect(s_collisionHook, s_collisionRel, VA_COLLISION_CALL, Collision);
	StockCode::Observe(s_blastHook, VA_BLAST_WALKED, sizeof kBlastWalked, BlastRouter);
	StockCode::Observe(s_stampHook, VA_STAMP, sizeof kStamp, StampRouter);
}

void LuaExtensions::Uninstall()
{
	s_collisionHook.reset();
	s_blastHook.reset();
	s_stampHook.reset();
	s_hostCount = 0;
}

#endif
