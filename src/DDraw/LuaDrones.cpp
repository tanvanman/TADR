#include "LuaDrones.h"

#if LUA_ENABLE

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstddef>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "LuaFacts.h"
#include "LuaUnits.h"
#include "StockCode.h"
#include "hook/hook.h"
#include "iddrawsurface.h"
#include "tamem.h"
#include "tafunctions.h"

namespace
{
	using LuaFacts::TypeWeapon;
	using LuaFacts::OnMap;
	using LuaFacts::PointOf;

	//   0x48CE15  in the search for the unit under the pointer (0x48CD80), its only call of the hit test
	//             0x48C6A0(unit, point). A drone of this machine's player answers no: the pointer finds
	//             what is under it.
	//   0x402518  in the order the game gives an aircraft that has set down on a unit with IsAirBase
	//             (SelfRepair, 0x402430), its only call of the repair's step. A drone aboard its
	//             mothership gets none there: its pads mend it, and one she takes apart is not mended.
	//   0x40B530  (player, place, reach, found): a player's pads near an aircraft under 3/4 of its health.
	//             Its attack, guard and patrol orders ask, and send it to one; none is found for a
	//             drone. All seven callers have an empty list and the aircraft's own place (+0x6A).
	//   0x43F0E0  the action the game gives a unit for a command      0x43AFC0  gives a unit an order
	//   0x43E060  a piece's place on the map                          0x48AAC0  puts a unit on a piece, or takes it off
	//   0x4384A0  takes a unit's orders away and gives it the one of a carried unit (BeCarried). The
	//             attach does it itself (0x48AD1F), but not on a unit with IsAirBase, whose aircraft
	//             keep their orders and take off by them.
	//   0x438650  a unit reclaim's step: the hit points it takes in so many ticks (reclaimer, unit, ticks)
	//   0x41BD10  a repair's step (repairer, unit, work): 0 for a unit that is whole, or with no energy for it
	//   0x489BB0  damage: kind 5 is a reclaim's, whose last hit pays the metal (0x486C9E)
	const DWORD VA_HIT_CALL = 0x0048CE15u, VA_HIT_TEST = 0x0048C6A0u, VA_MEND_CALL = 0x00402518u, VA_REPAIR_STEP = 0x0041BD10u,
		VA_FIND_PADS = 0x0040B530u;
	const struct PadsCall { DWORD at, orAt; } kPadsAt[] = {        // orAt: where Escalation has it, 13 bytes on; or 0
		{ 0x0041055Fu, 0 }, { 0x004109B9u, 0 }, { 0x00410F95u, 0 }, { 0x00412613u, 0x00412620u }, { 0x00412B91u, 0x00412B9Eu },
		{ 0x00413ADCu, 0x00413AE9u }, { 0x004153E3u, 0 },
	};
	const int kPadsCalls = _countof(kPadsAt);
	typedef int (__stdcall *HitFn)(const UnitStruct* unit, const void* point);
	typedef char* (__stdcall *ActionForFn)(int* out, unsigned command, UnitStruct* unit, UnitStruct* target, const int* point);
	typedef void (__stdcall *OrderGiveFn)(int action, int shift, UnitStruct* unit, UnitStruct* target, const int* point, int p1, int p2);
	typedef int* (__stdcall *PiecePlaceFn)(int out[3], const UnitStruct* unit, int piece);
	typedef int (__stdcall *AttachFn)(UnitStruct* unit, UnitStruct* carrier, int piece, int how);
	typedef int (__stdcall *ReclaimStepFn)(const UnitStruct* reclaimer, const UnitStruct* unit, int ticks);
	typedef int (__stdcall *RepairStepFn)(UnitStruct* repairer, UnitStruct* unit, float work);
	typedef void (__stdcall *DamageFn)(UnitStruct* from, UnitStruct* to, int damage, int kind, int more);
	const HitFn HitTest = reinterpret_cast<HitFn>(VA_HIT_TEST);
	const ActionForFn ActionFor = reinterpret_cast<ActionForFn>(0x0043F0E0u);
	const OrderGiveFn OrderGive = reinterpret_cast<OrderGiveFn>(0x0043AFC0u), OrderAppend = reinterpret_cast<OrderGiveFn>(0x0043ADC0u);
	const PiecePlaceFn PiecePlace = reinterpret_cast<PiecePlaceFn>(0x0043E060u);
	const AttachFn AttachTo = reinterpret_cast<AttachFn>(0x0048AAC0u);
	typedef void (__stdcall *CarriedOrderFn)(UnitStruct* unit);
	const CarriedOrderFn CarriedOrder = reinterpret_cast<CarriedOrderFn>(0x004384A0u);
	const ReclaimStepFn ReclaimStep = reinterpret_cast<ReclaimStepFn>(0x00438650u);
	const RepairStepFn RepairStep = reinterpret_cast<RepairStepFn>(VA_REPAIR_STEP);
	const DamageFn Damage = reinterpret_cast<DamageFn>(0x00489BB0u);
	enum { COMMAND_MOVE = ordertype::MOVE, COMMAND_ATTACK = ordertype::ATTACK, COMMAND_GUARD = ordertype::DEFEND,
	       COMMAND_PATROL = ordertype::PATROL };       // 0x43F0E0's

	const int kReclaimEvery = 16, kReclaimTicks = 15;      // a reclaim's hits: one in 16 ticks, of 15 ticks' work (0x404961, 0x40483D)
	const int kLook = 5;            // ticks between two looks at where a drone is
	const int kCatch = 14;          // map pixels: a flying drone this near its piece settles on it
	const int kAhead = 12;          // ticks a drone looks ahead at the edge of its area
	const double kInside = 0.85;    // of the area: a drone that was outside goes on with its order here

	std::unique_ptr<SingleHook> s_hitHook, s_mendHook, s_padsHooks[kPadsCalls];
	BYTE s_padsRel[kPadsCalls][4];
	BYTE s_hitRel[4], s_mendRel[4];

	struct Drone
	{
		std::string type;
		UgTask task;                    // what it is to do; UG_TASK_NONE: nothing
		const UnitOrdersStruct* order;  // the engine's order for it, by its address and its own time; null: none was given yet
		unsigned orderAt;
		bool outside;                   // it is on its way back into the area
		bool sent;                      // that order is one of SendTo's
		int aim[3], aimAt;              // where it was last sent to dock or back inside, and when
		int since;                      // the tick its task was given
		int piece;                      // of the mothership: kept for it while it is on its way there; -1: none
		int home;                       // the piece it was last on; -1: none
		int line;                       // its place in the line for a repair pad; 0: not in it
		bool docked;                    // it was on the mothership at the last tick
		bool hurt;                      // and on a pad that has work to do on it
		bool reclaim;                   // it is taken apart
		bool ended;                     // and that has just ended it: it was not lost
		bool halt;                      // told to stop while it was paralysed: it stops after that
		int taken;                      // ticks since the last hit of that
	};
	typedef std::map<int, Drone> Drones;    // by the drone's number
	std::map<int, Drones> s_of;             // by its mothership's
	uint16_t s_mother[UG_UNIT_IDS];         // a drone's number -> its mothership's; 0: it is none
	int s_line;                         // the last place given in a line for a pad

	struct Event { int what, drone, piece; std::string type; };
	struct Lost { int mother; Event event; };
	std::vector<Lost> s_lost;           // drones whose number a new unit had before their mothership's Tick saw them gone

	Drones* Of(int mother)
	{
		const auto it = s_of.find(mother);
		return it != s_of.end() ? &it->second : NULL;
	}
	Drone* DroneAt(int id) { return s_mother[(uint16_t)id] ? &s_of[s_mother[(uint16_t)id]][id] : NULL; }
	void Clear()
	{
		s_of.clear();
		s_lost.clear();
		memset(s_mother, 0, sizeof s_mother);
	}
	// From now on it is that mothership's.
	void Take(int mother, int id, const Drone& d)
	{
		if (s_mother[(uint16_t)id])
			s_of[s_mother[(uint16_t)id]].erase(id);
		s_mother[(uint16_t)id] = (uint16_t)mother;
		s_of[mother][id] = d;
	}
	// They are no one's from now on.
	Drones LetGo(int mother)
	{
		Drones hers = std::move(s_of[mother]);
		s_of.erase(mother);
		for (const auto& each : hers)
			s_mother[(uint16_t)each.first] = 0;
		return hers;
	}

	int Now() { return (*TAmainStruct_PtrPtr)->GameTime; }

	UnitStruct* Living(int id)          // and not one that dies just now
	{
		UnitStruct* unit = LuaFacts::UnitAt(id);
		return unit && !(unit->UnitSelected & UnitDying_State) && unit->UnitType ? unit : NULL;
	}
	bool Unfinished(const UnitStruct* unit) { return unit->Nanoframe != 0.0f; }
	bool DecidesHere(const UnitStruct* unit)        // this machine does, for the unit's player
	{
		const TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
		const int type = unit->cOwnerID < 10 ? ta->Players[unit->cOwnerID].My_PlayerType : 0;
		return type == Player_LocalHuman || type == Player_LocalAI;
	}
	using LuaFacts::Paralysed;
	bool Flies(const UnitStruct* unit) { return (unit->UnitType->UnitTypeMask_0 & UNITINFOMASK_0::canfly) != 0; }
	const int* PlaceOf(const UnitStruct* unit) { return reinterpret_cast<const int*>(&unit->XPos__); }

	double Far(const int* a, const int* b)      // map pixels, over the ground
	{
		const double dx = ((double)a[0] - b[0]) / 65536.0, dz = ((double)a[2] - b[2]) / 65536.0;
		return std::sqrt(dx * dx + dz * dz);
	}
	// What 0x49ABB0 asks before it lets a weapon engage a unit, less its last question, whether the
	// target is within the weapon's range now: a drone flies there.
	bool MayHit(const WeaponStruct* w, const UnitStruct* target)
	{
		const int sea = (*TAmainStruct_PtrPtr)->SeaLevel, y = (short)target->ZPos, tall = (short)target->UnitType->Z_Width;
		const bool air = (target->UnitSelected & UnitLayer_Mask) == UnitLayer_Air;
		const unsigned long type = target->UnitType->UnitTypeMask_0;
		if (w->WeaponTypeMask & WTM_WaterWeapon)
			return ((type & UNITINFOMASK_0::floater) || y <= sea) && (!(type & UNITINFOMASK_0::canhover) || y + tall / 2 <= sea);
		return y + tall > sea && (!(w->WeaponTypeMask & WTM_ToAirWeapon) || air) && (!(w->WeaponTypeMask & WTM_NotToAir) || !air);
	}
	int ReachOf(const UnitStruct* unit)
	{
		int most = 0;
		for (int i = 0; i < UG_WEAPONS; i++)
			if (const WeaponStruct* w = TypeWeapon(unit, i))
				most = max(most, (int)(unsigned short)w->Range);
		return most;
	}
	// The area round the mothership a drone stays in. One without a weapon has the length of a screen.
	int AreaOf(const UnitStruct* drone, const UgUnit* host)
	{
		const int range = UgHostDroneRange(host, drone->UnitType->UnitName), reach = range > 0 ? range : ReachOf(drone);
		return reach > 0 ? reach : 640;
	}

	bool Enemies(const UnitStruct* a, const UnitStruct* b) { return LuaFacts::OwnerBit(a->cOwnerID, b->cOwnerID) == LC_OWNER_ENEMY; }
	bool Sees(const UnitStruct* unit, UnitStruct* other)
	{
		TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
		return unit->cOwnerID < 10 && CheckUnitInPlayerLOS(&ta->Players[unit->cOwnerID], other);
	}

	// The order the engine is on for the drone's task, while it is in the unit's list.
	bool Ordered(const Drone& d, const UnitStruct* unit)
	{
		int n = 0;
		for (const UnitOrdersStruct* o = unit->UnitOrders; o && d.order && n < 64; o = o->NextOrder, n++)
			if (o == d.order)
				return o->StartTime == d.orderAt;
		return false;
	}
	bool Give(Drone& d, UnitStruct* unit, unsigned command, UnitStruct* target, const int* point, bool after = false)
	{
		int action = 0;
		const char* found = ActionFor(&action, command, unit, target, point);
		if (!found || !*found)
			return false;
		// after: not as a click with Shift, which takes an order near the point away again
		(after ? OrderAppend : OrderGive)((unsigned char)*found, after, unit, target, point, 0, 0);
		if (after)
			return true;
		d.sent = false;
		// not always the first: a drone that has just left its dock still has the engine's order of one that is carried
		d.order = NULL;
		int n = 0;
		for (const UnitOrdersStruct* o = unit->UnitOrders; o && n < 64; o = o->NextOrder, n++)
			if (o->COBHandler_index == (unsigned char)*found)
				d.order = o;
		d.orderAt = d.order ? d.order->StartTime : 0;
		return d.order != NULL;
	}

	void Settle(const UnitStruct* mother, UnitStruct* unit)
	{
		if (unit->TransporterUnit_p == mother && (mother->UnitType->UnitTypeMask_0 & UNITINFOMASK_0::isairbase))
			CarriedOrder(unit);
	}
	bool PutOn(UnitStruct* mother, UnitStruct* unit, int piece)
	{
		AttachTo(unit, mother, piece, 1);
		Settle(mother, unit);
		return unit->TransporterUnit_p == mother;
	}

	bool Travels(int what) { return what == UG_TASK_GOTO || what == UG_TASK_ATTACK || what == UG_TASK_STRIKE || what == UG_TASK_GUARD || what == UG_TASK_PATROL; }

	// The engine's orders for the task. false: the engine has none for it, or its target is gone.
	bool Start(Drone& d, UnitStruct* unit)
	{
		int at[3];
		switch (d.task.what)
		{
		case UG_TASK_GOTO:
			PointOf(d.task.points[0], at);
			return Give(d, unit, COMMAND_MOVE, NULL, at);
		case UG_TASK_ATTACK:
		case UG_TASK_GUARD:
		{
			UnitStruct* target = Living(d.task.target);
			return target && Give(d, unit, d.task.what == UG_TASK_ATTACK ? COMMAND_ATTACK : COMMAND_GUARD, target, PlaceOf(target));
		}
		case UG_TASK_STRIKE:
			PointOf(d.task.points[0], at);
			return Give(d, unit, COMMAND_ATTACK, NULL, at);
		case UG_TASK_PATROL:
		{
			const int here[3] = { PlaceOf(unit)[0], PlaceOf(unit)[1], PlaceOf(unit)[2] };
			PointOf(d.task.points[0], at);
			if (!Give(d, unit, COMMAND_PATROL, NULL, at))
				return false;
			for (int i = 1; i < d.task.count; i++)
			{
				PointOf(d.task.points[i], at);
				Give(d, unit, COMMAND_PATROL, NULL, at, true);
			}
			if (d.task.count == 1)          // between it and where the drone is now, as the player's own patrol
				Give(d, unit, COMMAND_PATROL, NULL, here, true);
			LuaUnits::OwnPoints(unit);
			return true;
		}
		}
		return false;
	}

	UnitStruct* OnPiece(const UnitStruct* mother, int piece)
	{
		for (UnitStruct* c = LuaFacts::NextCarried(mother, NULL); c; c = LuaFacts::NextCarried(mother, c))
			if (c->CarrierPiece == piece)
				return c;
		return NULL;
	}
	bool Free(int mother, const UnitStruct* unit, int piece, int but)
	{
		const UnitStruct* on = OnPiece(unit, piece);
		if (on && on->UnitInGameIndex != but)
			return false;
		return !LuaDrones::Kept(mother, piece, but);
	}

	int Why(char* why, const char* format, const char* name = "")
	{
		_snprintf_s(why, UG_WHY, _TRUNCATE, format, name);
		return 0;
	}

	void End(Drone& d)
	{
		d.task.what = UG_TASK_NONE;
		d.order = NULL;
		d.piece = -1;
		d.line = 0;
		d.outside = false;
	}

	// Where it is, with nothing to do.
	void Stop(Drone& d, UnitStruct* unit)
	{
		Give(d, unit, COMMAND_MOVE, NULL, PlaceOf(unit));
		d.order = NULL;
	}

	const char kFar[] = "out of the drones' range";

	// How far from the mothership's place the task takes the drone; below 0: it has none, or none any more.
	double GoalFar(const Drone& d, const UnitStruct* mother)
	{
		int at[3];
		if (d.task.what == UG_TASK_ATTACK || d.task.what == UG_TASK_GUARD)
		{
			const UnitStruct* target = Living(d.task.target);
			return target ? Far(PlaceOf(target), PlaceOf(mother)) : -1;
		}
		PointOf(d.task.points[0], at);
		return Far(at, PlaceOf(mother));
	}
	int GoalReach(const Drone& d, const UnitStruct* unit, int area)
	{
		return d.task.what == UG_TASK_ATTACK || d.task.what == UG_TASK_STRIKE ? area + ReachOf(unit) : area;
	}

	// A patrol goes between those of its points that lie in the area now.
	bool Within(Drone& d, const UnitStruct* mother, int area, UgTask* out)
	{
		*out = d.task;
		if (d.task.what != UG_TASK_PATROL)
			return true;
		out->count = 0;
		for (int i = 0, at[3]; i < d.task.count; i++)
		{
			PointOf(d.task.points[i], at);
			if (Far(at, PlaceOf(mother)) <= area)
				memcpy(out->points[out->count++], d.task.points[i], sizeof d.task.points[i]);
		}
		return out->count > 0;
	}
	bool Begin(Drone& d, UnitStruct* unit, const UnitStruct* mother, int area)
	{
		const UgTask whole = d.task;
		UgTask now;
		if (!Within(d, mother, area, &now))
			return false;
		d.task = now;
		const bool given = Start(d, unit);
		d.task = whole;
		return given;
	}

	// Sends the drone to a point, again when that has moved or the order for it is over.
	void SendTo(Drone& d, UnitStruct* unit, const int at[3], double slack)
	{
		if (d.sent && Ordered(d, unit) && Far(at, d.aim) < slack)
			return;
		memcpy(d.aim, at, sizeof d.aim);
		d.sent = Give(d, unit, COMMAND_MOVE, NULL, at);
	}

	// Off its piece: an aircraft where it is, any other beside the mothership, on ground it can stand on.
	bool Launch(UnitStruct* mother, UnitStruct* unit)
	{
		char why[UG_WHY];
		const int id = unit->UnitInGameIndex;
		if (LuaUnits::SetDown(mother, id, NULL, why))
			return true;
		if (Flies(unit))
			return false;
		const int start = (max((int)mother->SizeFootX, (int)mother->SizeFootZ) + max((int)unit->SizeFootX, (int)unit->SizeFootZ)) * 8 + 8;
		for (int ring = 0; ring < 3; ring++)
			for (int turn = 0; turn < 8; turn++)
			{
				const double xz[2] = { mother->XPos + (start + ring * 24) * std::cos(turn * 0.7853981634), mother->YPos + (start + ring * 24) * std::sin(turn * 0.7853981634) };
				if (LuaUnits::SetDown(mother, id, xz, why))
					return true;
			}
		return false;
	}

	// On its way to a piece: true once it is on it.
	bool Dock(Drone& d, UnitStruct* mother, UnitStruct* unit)
	{
		int at[3] = { 0, 0, 0 };
		PiecePlace(at, mother, d.piece);
		const double far_ = Far(PlaceOf(unit), at);
		const int waited = Now() - d.since;
		if (Flies(unit))
		{
			// The longer it tries, the farther it may be: one that cannot hover passes over its piece.
			const int near_ = kCatch + (waited > 300 ? min((waited - 300) / 30, 30) : 0);
			if (far_ <= near_ && std::abs(PlaceOf(unit)[1] - at[1]) < (waited > 600 ? 400 : 24) * 65536)
				return PutOn(mother, unit, d.piece);
			if (Now() - d.aimAt < kLook)
				return false;
			// ahead of a piece that moves, by the time the drone takes to it
			const double speed = unit->UnitType->lRawSpeed_maxvelocity / 65536.0, ticks = speed > 0 ? min(far_ / speed, 90.0) : 0;
			int to[3] = { at[0], at[1], at[2] };
			if (mother->Mover)
			{
				to[0] += (int)(LuaUnits::Step(mother, 0) * ticks);
				to[2] += (int)(LuaUnits::Step(mother, 2) * ticks);
			}
			d.aimAt = Now();
			SendTo(d, unit, to, 3);
			return false;
		}
		const int size = (max((int)mother->SizeFootX, (int)mother->SizeFootZ) + max((int)unit->SizeFootX, (int)unit->SizeFootZ)) * 8;
		if (Far(PlaceOf(unit), PlaceOf(mother)) <= size + 40)
			return PutOn(mother, unit, d.piece);
		if (Now() - d.aimAt >= 15)
		{
			d.aimAt = Now();
			SendTo(d, unit, PlaceOf(mother), 24);
		}
		return false;
	}

	// Whether the drone is repaired on that piece of its mothership's.
	bool Mends(const UgUnit* host, int piece, const UnitStruct* drone) { return (UgHostRepairs(host, piece, drone->UnitType->UnitName) & UG_REPAIRS_DRONES) != 0; }

	bool HasPad(const UgUnit* host, const UnitStruct* drone)
	{
		for (int h = 0, piece; (piece = UgHostHardpointPiece(host, h)) >= 0; h++)
			if (Mends(host, piece, drone))
				return true;
		return false;
	}
	int PadFor(int mother, const UnitStruct* unit, const UgUnit* host, int drone)
	{
		for (int h = 0, piece; (piece = UgHostHardpointPiece(host, h)) >= 0; h++)
			if (Mends(host, piece, Living(drone)) && Free(mother, unit, piece, drone))
				return piece;
		return -1;
	}

	// Setting a drone down, putting it on a piece, damaging it and the spray of work on it (script:NanoFrom)
	// may run a script, which may end the drone or give all of them to another unit (self:Become): no
	// Drone& is good after one. This drone is off its piece:
	void Launched(int id)
	{
		if (Drone* d = DroneAt(id))
		{
			d->docked = false;
			d->order = NULL;
		}
	}

	void Docked(Drone& d, int id, UnitStruct* mother, UgUnit* host, UnitStruct* unit, std::vector<Event>& events)
	{
		const unsigned most = unit->UnitType->MaxHealth;     // compared unsigned, as the engine does (0x4024B6)
		if ((mother->UnitType->UnitTypeMask_0 & UNITINFOMASK_0::isairbase) && !Ordered(d, unit))
		{	// what else gives it an order there would have it take off
			Settle(mother, unit);
			d.order = unit->UnitOrders;
			d.orderAt = d.order ? d.order->StartTime : 0;
			d.sent = false;
		}
		d.docked = true;
		if (d.reclaim)
		{
			if (Paralysed(mother))
				return;
			const bool hit = ++d.taken >= kReclaimEvery;
			if (hit)
				d.taken = 0;
			LuaUnits::Spray(mother, unit);
			if (hit && Living(id) == unit)
				Damage(mother, unit, ReclaimStep(mother, unit, kReclaimTicks), 5, 0);
			if (Drone* now = Living(id) ? NULL : DroneAt(id))
				now->ended = true;
			return;
		}
		if (Travels(d.task.what))
		{
			if (!Paralysed(mother) && Launch(mother, unit))
				Launched(id);
			return;
		}
		if (!Mends(host, unit->CarrierPiece, unit))
			return;
		if ((unsigned)unit->Health < most)
		{
			d.hurt = true;
			if (!Paralysed(mother) && RepairStep(mother, unit, (float)(mother->UnitType->nWorkerTime / 30)))
				LuaUnits::Spray(mother, unit);
		}
		else if (d.hurt)
		{
			d.hurt = false;
			events.push_back({ UG_DRONE_REPAIRED, id, unit->CarrierPiece, d.type });
		}
	}

	void Out(Drone& d, int id, UnitStruct* mother, UgUnit* host, UnitStruct* unit, std::vector<Event>& events)
	{
		if (Paralysed(unit))
			return;
		if (d.halt && d.task.what == UG_TASK_NONE)
			Stop(d, unit);
		d.halt = false;
		if (d.task.what == UG_TASK_REPAIR && !HasPad(host, unit))
		{	// she has none any more: another unit in her place
			End(d);
			events.push_back({ UG_DRONE_IDLE, id, -1, d.type });
			return;
		}
		if (d.task.what == UG_TASK_REPAIR && d.piece < 0)
		{	// in the line: the first in it that can come takes the first pad that is free
			bool first = true;
			const int her = (uint16_t)mother->UnitInGameIndex;
			Drones& hers = s_of[her];
			for (const auto& each : hers)
			{
				const UnitStruct* other = each.second.line && each.second.piece < 0 && each.second.line < d.line ? Living(each.first) : NULL;
				first = first && !(other && !other->TransporterUnit_p && !Paralysed(other));
			}
			d.piece = first ? PadFor(her, mother, host, id) : -1;
			if (d.piece >= 0)
				d.since = Now();
			else if (first)
				for (auto& each : hers)
				{	// one that is whole and has nothing to do makes room
					UnitStruct* on = each.second.docked && !each.second.reclaim && !each.second.hurt && each.second.task.what == UG_TASK_NONE
						? Living(each.first) : NULL;
					if (!on || on->TransporterUnit_p != mother || !Mends(host, on->CarrierPiece, on))
						continue;
					each.second.task.what = UG_TASK_GUARD;
					each.second.task.target = her;
					break;
				}
		}
		if (d.task.what == UG_TASK_DOCK || (d.task.what == UG_TASK_REPAIR && d.piece >= 0))
		{
			Drone* now = Dock(d, mother, unit) ? DroneAt(id) : NULL;
			if (now)
				End(*now);
			return;
		}
		if ((Now() + id) % kLook)
			return;
		const int area = AreaOf(unit, host), *home = PlaceOf(mother), *here = PlaceOf(unit);
		const double far_ = Far(here, home), goal = Travels(d.task.what) ? GoalFar(d, mother) : -1;
		const bool guards = d.task.what == UG_TASK_GUARD || d.task.what == UG_TASK_REPAIR;
		UgTask inside;
		if (Travels(d.task.what) && !(guards && goal >= 0)
			&& (goal < 0 || (d.task.what == UG_TASK_PATROL ? !Within(d, mother, area, &inside) : goal > GoalReach(d, unit, area))))
		{	// its target is gone, or out of its reach for good or for now
			End(d);
			events.push_back({ UG_DRONE_IDLE, id, -1, d.type });
		}
		const bool held = guards && goal > area;       // what it guards is outside: it waits at the edge
		// it turns back in time: where it will be by its own speed counts too
		const int next[3] = { here[0] + LuaUnits::Step(unit, 0) * kAhead, here[1], here[2] + LuaUnits::Step(unit, 2) * kAhead };
		if (far_ > area || (far_ > area * kInside && Far(next, home) > area) || (d.outside && (far_ > area * kInside || held)))
		{
			const double part = min(far_, area * 0.6) / max(far_, 1.0);
			int to[3] = { home[0] + (int)(((double)here[0] - home[0]) * part), home[1], home[2] + (int)(((double)here[2] - home[2]) * part) };
			if (held && far_ <= area)
			{
				const int* there = PlaceOf(Living(d.task.target));
				for (int i = 0; i < 3; i += 2)
					to[i] = home[i] + (int)(((double)there[i] - home[i]) * (area * 0.8 / goal));
			}
			d.outside = true;
			SendTo(d, unit, to, area * 0.1);
			return;
		}
		if (d.outside)
		{
			d.outside = false;
			d.order = NULL;
		}
		if (d.task.what == UG_TASK_REPAIR)
		{
			if (!Ordered(d, unit))
				Give(d, unit, COMMAND_GUARD, mother, home);
			return;
		}
		if (!Travels(d.task.what) || Ordered(d, unit))
			return;
		// No order of the engine for the task: none was given yet, or it is over.
		const bool again = !d.order || d.task.what == UG_TASK_GUARD || d.task.what == UG_TASK_PATROL
			|| (d.task.what == UG_TASK_ATTACK && Sees(unit, Living(d.task.target)));
		if (again && (d.order ? Now() - d.aimAt >= 30 : true))
		{
			d.aimAt = Now();
			if (Begin(d, unit, mother, area))
				return;
		}
		else if (again)
			return;
		End(d);
		events.push_back({ UG_DRONE_IDLE, id, -1, d.type });
	}

	int __stdcall PointerHit(const UnitStruct* unit, const void* point)
	{
		if (unit->cOwnerID == (unsigned char)(*TAmainStruct_PtrPtr)->LocalHumanPlayer_PlayerID && LuaDrones::MotherOf((uint16_t)unit->UnitInGameIndex))
			return 0;
		return HitTest(unit, point);
	}

	void __stdcall FindPads(int player, const int* place, int reach, void* found)
	{
		const TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
		const UnitStruct* unit = reinterpret_cast<const UnitStruct*>(reinterpret_cast<const BYTE*>(place) - offsetof(UnitStruct, XPos__));
		if (unit >= ta->BeginUnitsArray_p && unit < ta->BeginUnitsArray_p + ta->UnitArraySlots && LuaDrones::MotherOf((uint16_t)unit->UnitInGameIndex))
			return;
		reinterpret_cast<void (__stdcall*)(int, const int*, int, void*)>(VA_FIND_PADS)(player, place, reach, found);
	}

	int __stdcall Mend(UnitStruct* pad, UnitStruct* unit, float work)
	{
		return LuaDrones::MotherOf((uint16_t)unit->UnitInGameIndex) == (uint16_t)pad->UnitInGameIndex ? 0 : RepairStep(pad, unit, work);
	}
}

void LuaDrones::Install()
{
	Clear();
	s_line = 0;
	if (!StockCode::CallsTo(VA_HIT_CALL, VA_HIT_TEST) || !StockCode::Redirect(s_hitHook, s_hitRel, VA_HIT_CALL, PointerHit))
		IDDrawSurface::OutptFmtTxt("[Units] the engine's call at 0x%X is not the stock one: the pointer finds a player's own drones", VA_HIT_CALL);
	if (!StockCode::CallsTo(VA_MEND_CALL, VA_REPAIR_STEP) || !StockCode::Redirect(s_mendHook, s_mendRel, VA_MEND_CALL, Mend))
		IDDrawSurface::OutptFmtTxt("[Units] the engine's call at 0x%X is not the stock one: an aircraft base mends its drones wherever they sit", VA_MEND_CALL);
	for (int i = 0; i < kPadsCalls; i++)
	{
		const PadsCall& pads = kPadsAt[i];
		const DWORD at = pads.orAt && StockCode::CallsTo(pads.orAt, VA_FIND_PADS) ? pads.orAt : pads.at;
		if (!StockCode::CallsTo(at, VA_FIND_PADS) || !StockCode::Redirect(s_padsHooks[i], s_padsRel[i], at, FindPads))
			IDDrawSurface::OutptFmtTxt("[Units] the engine's call at 0x%X is not the stock one: a hurt drone may go to an air base by itself", pads.at);
	}
}

void LuaDrones::Uninstall()
{
	s_hitHook.reset();
	s_mendHook.reset();
	for (auto& hook : s_padsHooks)
		hook.reset();
	Clear();
}

bool LuaDrones::Has(int mother)
{
	const Drones* hers = Of(mother);
	return (hers && !hers->empty()) || std::any_of(s_lost.begin(), s_lost.end(), [mother](const Lost& l) { return l.mother == mother; });
}

void LuaDrones::Finished(const UnitStruct* mother, UnitStruct* drone)
{
	if (MotherOf((uint16_t)drone->UnitInGameIndex) == (uint16_t)mother->UnitInGameIndex)
		Settle(mother, drone);
}

int LuaDrones::MotherOf(int drone)
{
	return s_mother[(uint16_t)drone];
}

bool LuaDrones::Kept(int mother, int piece, int but)
{
	if (const Drones* hers = Of(mother))
		for (const auto& each : *hers)
			if (each.first != but && each.second.piece == piece && Living(each.first))
				return true;
	return false;
}

bool LuaDrones::Height(const UnitStruct* unit, int* height)
{
	const Drone* d = DroneAt((uint16_t)unit->UnitInGameIndex);
	if (!d || d->piece < 0)
		return false;
	// A drone that has landed takes off first, to a height of the order's own (its state 1); with the
	// piece's in its place it would never get there, and never set out.
	const UnitOrdersStruct* order = unit->UnitOrders;
	if (order && order->State < 2)
		return false;
	const UnitStruct* mother = Living(LuaDrones::MotherOf((uint16_t)unit->UnitInGameIndex));
	int at[3] = { 0, 0, 0 };
	if (!mother)
		return false;
	PiecePlace(at, mother, d->piece);
	if (Far(at, PlaceOf(unit)) > 200)
		return false;
	*height = at[1];
	return true;
}

void LuaDrones::Reordered(const UnitStruct* drone)
{
	if (Drone* d = DroneAt((uint16_t)drone->UnitInGameIndex))
	{
		d->order = NULL;
		d->sent = false;
	}
}

void LuaDrones::Begun(const UnitStruct* mother, const UnitStruct* drone)
{
	const int id = (uint16_t)drone->UnitInGameIndex;
	const Drone* gone = DroneAt(id);            // the engine gives a dead unit's number to the next one
	if (gone && !gone->ended && DecidesHere(mother))
		s_lost.push_back({ MotherOf(id), { UG_DRONE_LOST, id, gone->home, gone->type } });
	Drone d = {};
	d.type = drone->UnitType->UnitName;
	d.piece = -1;
	d.home = drone->CarrierPiece;
	d.docked = true;
	Take((uint16_t)mother->UnitInGameIndex, (uint16_t)drone->UnitInGameIndex, d);
}

int LuaDrones::Task(UnitStruct* mother, UgUnit* host, int drone, const UgTask& task, char* why)
{
	Drone* const found = DroneAt(drone);
	const int id = (uint16_t)mother->UnitInGameIndex;
	UnitStruct* unit = Living(drone);
	if (!found || MotherOf(drone) != id || !unit)
		return Why(why, "the unit is not a drone of this unit");
	Drone& d = *found;
	if (Unfinished(unit))
		return Why(why, "the drone is not finished");
	const bool carried = unit->TransporterUnit_p == mother;
	const int area = AreaOf(unit, host);
	int at[3];
	for (int i = 0; i < task.count; i++)
	{
		if (!OnMap(task.points[i]))
			return Why(why, "the point is not on the map");
		PointOf(task.points[i], at);
		if (Far(at, PlaceOf(mother)) > area + (task.what == UG_TASK_STRIKE ? ReachOf(unit) : 0))
			return Why(why, kFar);
	}
	if (Travels(task.what) && !LuaUnits::Moves(unit->UnitType))
		return Why(why, "%.31s does not move", unit->UnitType->UnitName);
	switch (task.what)
	{
	case UG_TASK_ATTACK:
	case UG_TASK_GUARD:
	{
		UnitStruct* target = Living(task.target);
		const bool attack = task.what == UG_TASK_ATTACK;
		if (!target || !Sees(unit, target))
			return Why(why, "the unit is gone, or out of sight");
		if (target == unit)
			return Why(why, attack ? "a drone does not attack itself" : "a drone does not guard itself");
		if (attack != Enemies(unit, target))
			return Why(why, attack ? "it is no enemy" : "it is an enemy");
		bool can = !attack;
		for (int i = 0; i < UG_WEAPONS && !can; i++)
			can = TypeWeapon(unit, i) && MayHit(TypeWeapon(unit, i), target);
		if (!can)
			return Why(why, "the drone has no weapon for it");
		if (Far(PlaceOf(target), PlaceOf(mother)) > area + (attack ? ReachOf(unit) : 0))
			return Why(why, kFar);
		break;
	}
	case UG_TASK_STRIKE:
	{
		bool can = false;
		for (int i = 0; i < UG_WEAPONS && !can; i++)
			can = TypeWeapon(unit, i) && !(TypeWeapon(unit, i)->WeaponTypeMask & WTM_ToAirWeapon);
		if (!can)
			return Why(why, "the drone has no weapon for it");
		break;
	}
	case UG_TASK_DOCK:
		if (task.piece < 0 || task.piece > 126)
			return Why(why, "a unit is carried on one of the model's first 127 pieces");
		if (!Free(id, mother, task.piece, drone))
			return Why(why, "the piece is taken");
		break;
	case UG_TASK_REPAIR:
		if (!HasPad(host, unit))
			return Why(why, "the unit has no repair pad for drones");
		if ((unsigned)unit->Health >= unit->UnitType->MaxHealth)
			return Why(why, "the drone is not damaged");
		break;
	case UG_TASK_RECLAIM:
		if (!carried)
			return Why(why, "the drone is not docked");
		if (d.reclaim)
			return 1;
		End(d);
		d.reclaim = true;
		d.taken = 0;
		return 1;
	case UG_TASK_KEEP:
		d.reclaim = false;
		return 1;
	default:
		break;
	}
	d.reclaim = false;
	if (task.what != UG_TASK_HALT && !memcmp(&task, &d.task, sizeof task))
		return 1;                           // what it is doing already
	End(d);
	if (task.what == UG_TASK_HALT)
	{
		d.halt = !carried && Paralysed(unit);
		if (!carried && !d.halt)
			Stop(d, unit);
		return 1;
	}
	d.halt = false;
	d.since = Now();
	d.aimAt = 0;
	if (task.what == UG_TASK_DOCK && carried)
	{
		if (unit->CarrierPiece != task.piece)
			PutOn(mother, unit, task.piece);
		return 1;
	}
	if (task.what == UG_TASK_REPAIR && carried && Mends(host, unit->CarrierPiece, unit))
		return 1;                           // it is on one
	d.task = task;
	d.piece = task.what == UG_TASK_DOCK ? task.piece : -1;
	if (task.what == UG_TASK_REPAIR)
		d.line = ++s_line;
	return 1;
}

void LuaDrones::Tick(UnitStruct* mother, UgUnit* host)
{
	const int id = (uint16_t)mother->UnitInGameIndex;
	if (!DecidesHere(mother))
	{   // the script is told by the owner's machine of one that is lost (host.c's M_LOST)
		std::vector<int> gone;
		if (const Drones* hers = Of(id))
			for (const auto& each : *hers)
				if (!Living(each.first) || LuaUnits::BuiltBy(each.first) != id)
					gone.push_back(each.first);
		for (const int drone : gone)
		{
			s_mother[(uint16_t)drone] = 0;
			s_of[id].erase(drone);
		}
		return;
	}
	std::vector<Event> events;
	for (size_t i = 0; i < s_lost.size(); )
		if (s_lost[i].mother == id)
		{
			events.push_back(s_lost[i].event);
			s_lost.erase(s_lost.begin() + i);
		}
		else
			i++;
	std::vector<int> ids;
	if (const Drones* hers = Of(id))
		for (const auto& each : *hers)
			ids.push_back(each.first);
	for (const int drone : ids)
	{
		if (Living(id) != mother || LuaUnits::HostOf(mother) != host)       // a script has run: Launched
			return;
		if (MotherOf(drone) != id)
			continue;
		Drone& d = *DroneAt(drone);
		UnitStruct* unit = Living(drone);
		if (!unit || unit->cOwnerID != mother->cOwnerID || LuaUnits::BuiltBy(drone) != id)
		{
			if (!d.ended)
				events.push_back({ UG_DRONE_LOST, drone, d.home, d.type });
			s_mother[(uint16_t)drone] = 0;
			s_of[id].erase(drone);
			continue;
		}
		// No box, group or key of the player's selects it, and the computer player's planners leave it out:
		// all ask for this bit (engine map, cob.md and orders.md).
		unit->UnitSelected &= ~(unsigned)(UnitValid2_State | UnitSelected_State);
		unit->UnitSelected = (unit->UnitSelected & ~(unsigned)UnitStanding_State) | (mother->UnitSelected & UnitStanding_State);
		if (unit->TransporterUnit_p == mother)
			d.home = unit->CarrierPiece;
		if (Unfinished(unit))
			continue;
		if (unit->TransporterUnit_p == mother)
		{
			if (d.task.what != UG_TASK_REPAIR)
				Docked(d, drone, mother, host, unit, events);
			else if (!Paralysed(mother) && Launch(mother, unit))        // docked where no one repairs: it goes out to a pad
				Launched(drone);
		}
		else if (!unit->TransporterUnit_p)
		{
			if (d.docked)
				d.order = NULL;             // the one it had aboard
			d.docked = d.reclaim = false;
			Out(d, drone, mother, host, unit, events);
		}
	}
	for (const Event& e : events)
	{	// each may run the script, which may end the unit
		UnitStruct* still = Living(id);
		UgUnit* now = still ? LuaUnits::HostOf(still) : NULL;
		if (now != host)
			return;
		UgHostDrone(host, e.what, e.drone, e.piece, e.type.c_str());
	}
}

void LuaDrones::MotherGone(int mother, const UgUnit* host, bool died)
{
	s_lost.erase(std::remove_if(s_lost.begin(), s_lost.end(), [mother](const Lost& l) { return l.mother == mother; }), s_lost.end());
	if (!Of(mother))
		return;
	const Drones hers = LetGo(mother);
	for (const auto& each : hers)
	{
		UnitStruct* unit = Living(each.first);
		const bool stay = UgHostDronesStay(host, each.second.type.c_str()) != 0;
		if (!unit || !DecidesHere(unit) || LuaUnits::BuiltBy(each.first) != mother)      // it died in this tick too, and its number may be another unit's
			continue;
		unit->UnitSelected |= UnitValid2_State;
		// one hit may not do: 30000 less a fifth for a veteran (0x489BF3)
		for (int n = 0; n < 8 && died && !stay && !unit->TransporterUnit_p && Living(each.first) == unit; n++)
			Damage(unit, unit, 30000, 3, 0);
	}
}

void LuaDrones::Passed(int from, int to, const UgUnit* heir)
{
	for (Lost& l : s_lost)
		if (l.mother == from)
			l.mother = to;
	if (!Of(from))
		return;
	for (const auto& each : LetGo(from))
	{
		if (LuaUnits::BuiltBy(each.first) != (heir ? to : 0))      // PassBuilt has been: as in MotherGone
			continue;
		if (heir && UgHostDroneType(heir, each.second.type.c_str()))
		{
			Drone d = each.second;
			d.piece = d.home = -1;
			if (d.task.what == UG_TASK_DOCK)
				d.task.what = UG_TASK_NONE;
			Take(to, each.first, d);
		}
		else if (UnitStruct* unit = Living(each.first))
			unit->UnitSelected |= UnitValid2_State;
	}
}

void LuaDrones::Ranges(const UnitStruct* mother, const UgUnit* host, _OFFSCREEN* ctx, void* view, int colour)
{
	typedef void (__stdcall *CircleFn)(_OFFSCREEN*, void*, const void* centre, int radius, int colour, const char* label, int labelSlot);
	const CircleFn Circle = reinterpret_cast<CircleFn>(0x00438EA0u);
	const int id = (uint16_t)mother->UnitInGameIndex;
	int slot = 0, area = 0;
	const Drones* const hers = Of(id);
	if (!hers)
		return;
	for (const auto& each : *hers)
	{
		const UnitStruct* unit = Living(each.first);
		if (!unit)
			continue;
		area = max(area, AreaOf(unit, host));
		const int reach = ReachOf(unit);
		if (unit->TransporterUnit_p || reach < 2)           // the engine's circle divides by zero at radius 1 (0x438EEE)
			continue;
		char label[80];
		_snprintf_s(label, _TRUNCATE, "%s range", unit->UnitType->Name);
		Circle(ctx, view, PlaceOf(unit), reach, colour, label, slot++ % 3);
	}
	if (area >= 2)
		Circle(ctx, view, PlaceOf(mother), area, colour, "drones' area", slot % 3);
}

namespace
{
	struct Saved { int drone; char type[32]; UgTask task; int piece, home, line, docked, hurt, reclaim, halt; };
}

void LuaDrones::Keep(int mother, std::vector<unsigned char>& out)
{
	const Drones* const hers = Of(mother);
	if (!hers)
		return;
	for (const auto& each : *hers)
	{
		const Drone& d = each.second;
		Saved k = {};
		k.drone = each.first;
		strncpy_s(k.type, d.type.c_str(), _TRUNCATE);
		k.task = d.task;
		k.piece = d.piece;
		k.home = d.home;
		k.line = d.line;
		k.docked = d.docked;
		k.hurt = d.hurt;
		k.reclaim = d.reclaim;
		k.halt = d.halt;
		const unsigned char* b = reinterpret_cast<const unsigned char*>(&k);
		out.insert(out.end(), b, b + sizeof k);
	}
}

void LuaDrones::Restore(int mother, const unsigned char* bytes, size_t size)
{
	if (size % sizeof(Saved))
		return;
	for (size_t at = 0; at < size; at += sizeof(Saved))
	{
		Saved k;
		memcpy(&k, bytes + at, sizeof k);
		if (k.drone <= 0 || k.drone > 0xFFFF || k.task.what < UG_TASK_NONE || k.task.what > UG_TASK_REPAIR
			|| !LuaUnits::PointsHold(k.task) || k.piece < -1 || k.piece > 126 || k.home < -1 || k.home > 126)
			continue;
		Drone d = {};
		k.type[sizeof k.type - 1] = 0;
		d.type = k.type;
		d.task = k.task;
		// the engine reads the carrier's model at a piece with no bound, and the mod may have another model by now
		const UnitStruct* her = Living(mother);
		d.piece = k.piece >= 0 && her && LuaUnits::HasPiece(her, k.piece) ? k.piece : -1;
		d.home = k.home >= 0 && her && LuaUnits::HasPiece(her, k.home) ? k.home : -1;
		if (d.task.what == UG_TASK_DOCK && d.piece < 0)
			d.task.what = UG_TASK_NONE;
		d.line = k.line;
		d.docked = k.docked != 0;
		d.hurt = k.hurt != 0;
		d.reclaim = k.reclaim != 0;
		d.halt = k.halt != 0;
		d.since = Now();
		if (d.line > s_line)
			s_line = d.line;
		Take(mother, k.drone, d);
	}
}

#endif
