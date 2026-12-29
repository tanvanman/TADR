#include "config.h"
#include "LuaUnits.h"

#if LUA_UNIT_SCRIPTS_ENABLE

#if !COB_INTERPRETER_ENABLE
#error "LUA_UNIT_SCRIPTS_ENABLE needs COB_INTERPRETER_ENABLE: CobInterpreter.cpp makes every call to the Lua host"
#endif

#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <new>
#include <set>
#include <string>
#include <vector>

#include "oddraw.h"
#include "tamem.h"
#include "tafunctions.h"
#include "iddrawsurface.h"
#include "CobInterpreter.h"
#include "CobVm.h"
#include "ScriptTrace.h"
#include "LuaDrones.h"
#include "LuaExtensions.h"
#include "LuaFacts.h"
#include "taHPI.h"
#include "PacketChatRouter.h"
#include "ChatHijackIds.h"
#include "TenPlayerReplay.h"
#include "hook/hook.h"
#include "StockCode.h"
#include "ExtraWeapons.h"
#include <math.h>
#include <algorithm>
#include <memory>
#include "../units/host.h"

struct LuaUnits::Unit
{
	unsigned char* cob;
	uint32_t pieces;        // of the animation block: the .cob's count
	UgUnit* host;
	bool created;           // Create has been asked for
	bool ticked;            // it has had a turn, so the engine's message that makes it on the other machines is out
	bool placed;            // `at` is the unit's place a tick ago
	int at[3], moved[3];    // that place, and how far the unit came from it in the tick: 65536 a map pixel
	// Its weapons' targets as the script wants them, by slot, each a unit's number or 0:
	int prefer[UG_WEAPONS];     // set with weapon:SetTarget, and held on the slot while the weapon can hit it
	struct Spot { bool set; short x, z; };
	Spot spot[UG_WEAPONS];      // the same for a point of the map, in map pixels: a slot has one of the two or neither
	int chosen[UG_WEAPONS];     // ChooseTarget's answer when the engine offered `offered`: given again for the same offer
	int offered[UG_WEAPONS];
	int quiet[UG_WEAPONS];      // the game tick until which ChooseTarget, which gave none, is not asked again
	// What it builds on its pieces, where this machine decides for it (the bays, below):
	struct Job { uint16_t id; bool paused; float speed; };      // the unit being built; the part of the build speed it gets
	struct Queued { uint16_t type; int count; };                // a type the player queued in the build menu, and how many
	Job jobs[UG_JOBS];
	int jobCount;
	Queued queue[UG_JOBS];
	int queueCount;
	int askAt;                  // the game tick from which script:ChooseHardpoint is asked again for the queue's first
	int refused;                // the type whose refusal by the game was last said
	bool building, switchedOn;  // the unit's building bit and its on bit, as this module last set them
	bool stance;                // its build stance when the queue was last looked at
	bool built;                 // it has built on its pieces: units may be known as built by it
	bool leaving;               // another unit has taken its place (self:Become): it leaves at the end of its tick
	bool unarmed;               // it had no gun to attack with when it was last seen selected (Unarmed)
	// How it moves, where this machine decides for it:
	float speedLimit, turnLimit;    // a part of the unit file's top speed and turn rate, 0 to 1; below 0: none
	int altitude;                   // the height an aircraft cruises at, in map pixels; below 0: the unit file's
	int moving;                     // UG_MOVE_* + 1 the script asked for, done at the end of the unit's tick; 0: nothing
	int goTo[3];                    // for UG_MOVE_GOTO: the point, 65536 a map pixel
	int after;                      // the unit whose place it took (self:Become), until that one has left the map's squares
	UnitOrdersStruct* went;         // the order self:GoTo or self:TakeOff put first, while it is in the unit's list
	unsigned wentAt;                // and that order's own time, by which it is told from another at its address
	UgTask task;                    // for MOVE_TASK: self:Attack, self:Guard or self:Patrol
	bool patrols;                   // the script's own patrol is what the unit has for orders
	// A change to another form of script.forms (self:Become):
	int changeTo, changeTicks;      // the type it is of from the end of its turn on, 0: none waits; and how long that takes
	int blendTicks, blendAt;        // while it comes to its new height, tilt and speed: how long, 0 for not now, and the game tick it began
	int blendHeight, blendSpeed;    // what it had then, 65536 a map pixel
	short blendPitch, blendBank;
};

volatile long LuaUnits::g_news;

namespace
{
	typedef LuaUnits::Unit Unit;

	// The engine's vtable of a COB object, as its runner calls it (CobInterpreter.cpp, EVERY EFFECT).
	const int GET_PIECE_XZ = 7, GET_PIECE_Y = 8;        // 0x480811, 0x48083F

	typedef void (__thiscall *DoneFn)(void* object, int32_t value);

	void* Slot(const void* object, unsigned offset) { return (*static_cast<void* const* const*>(object))[offset / 4]; }
	Unit* Of(void* unit) { return static_cast<Unit*>(unit); }

	char s_folder[64];              // of the units' scripts, with its backslash: where the last .cob was read
	uint16_t s_builtBy[UG_UNIT_IDS];    // unit number -> the number of the Lua unit it was built on a piece of; 0: none
	BYTE s_noBar[UG_UNIT_IDS];          // unit number -> no health bar is drawn (SetHealthBar)
	int s_kinds;                    // made and not dropped

	void UG Log(const char* line)
	{
		IDDrawSurface::OutptFmtTxt("%s", line);
		InterlockedExchange(&LuaUnits::g_news, 1);
	}

	// The folders' names as the exe has them: a mod can have others (Escalation's unitsE).
	const char* const kScriptsFolder = reinterpret_cast<const char*>(0x00503740u);
	const char* const kUnitsFolder = reinterpret_cast<const char*>(0x00503920u);

	// NAME.lua where the game has a units\NAME.fbi: a unit's own script, when it lies in scripts\ itself.
	bool UnitsOwn(const char* name)
	{
		char path[200];
		const char* dot = strrchr(name, '.');
		if (!dot || _snprintf_s(path, _TRUNCATE, "%s\\%.*s.fbi", kUnitsFolder, (int)(dot - name), name) < 0)
			return false;
		OPENTAFILE* file = fopen_HPI(path, const_cast<char*>("rb"));
		if (file)
			fclose_HPI(file);
		return file != NULL;
	}
	int UG IsUnitsOwn(const char* path) { return !strchr(path + 8, '/') && UnitsOwn(path + 8); }       // past scripts/

	// scripts/a/b.lua, as a script names a file: in the folder the engine reads the units' scripts
	// from, through the engine's reader, so in an archive or loose as every file of the game.
	void* UG Read(const char* path, size_t* size)
	{
		char name[160];
		if (_strnicmp(path, "scripts/", 8) || _snprintf_s(name, _TRUNCATE, "%s%s", s_folder, path + 8) < 0)
			return NULL;
		for (char* c = name; *c; c++)
			if (*c == '/')
				*c = '\\';
		unsigned got = 0;
		void* data = LuaUnits::ReadScript(name, &got);
		*size = got;
		return data;
	}
	void UG Release(void* data) { CobInterpreter::FreeFile(data); }

	double UG GameTime()
	{
		const TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
		return ta ? ta->GameTime / 30.0 : 0;
	}
	int UG Random(int n) { return CobInterpreter::Random(n); }

	int UG HasPiece(void* u, int piece) { return CobVm::Pieces::Has(Of(u)->cob, Of(u)->pieces, piece); }
	void UG Turn(void* u, int piece, int axis, int angle, int speed, int now) { CobVm::Pieces::Turn(Of(u)->cob, Of(u)->pieces, piece, axis, angle, speed, now != 0); }
	void UG Move(void* u, int piece, int axis, int distance, int speed, int now) { CobVm::Pieces::Move(Of(u)->cob, Of(u)->pieces, piece, axis, distance, speed, now != 0); }
	void UG Spin(void* u, int piece, int axis, int speed, int acceleration) { CobVm::Pieces::Spin(Of(u)->cob, Of(u)->pieces, piece, axis, speed, acceleration); }
	void UG StopSpin(void* u, int piece, int axis, int deceleration) { CobVm::Pieces::StopSpin(Of(u)->cob, Of(u)->pieces, piece, axis, deceleration); }
	void UG SetFlag(void* u, int piece, int flag, int on) { CobVm::Pieces::SetFlag(Of(u)->cob, Of(u)->pieces, piece, (unsigned)flag, on != 0); }
	int UG Angle(void* u, int piece, int axis) { return CobVm::Pieces::Angle(Of(u)->cob, Of(u)->pieces, piece, axis); }
	int UG Offset(void* u, int piece, int axis) { return CobVm::Pieces::Offset(Of(u)->cob, Of(u)->pieces, piece, axis); }
	int UG Turning(void* u, int piece, int axis) { return CobVm::Pieces::Turning(Of(u)->cob, Of(u)->pieces, piece, axis); }
	int UG Moving(void* u, int piece, int axis) { return CobVm::Pieces::Moving(Of(u)->cob, Of(u)->pieces, piece, axis); }
	void UG Rest(void* u) { CobVm::Pieces::Rest(Of(u)->cob, Of(u)->pieces); }
	void UG Step(void* u) { CobVm::Pieces::Step(Of(u)->cob, Of(u)->pieces, 1); }

	int32_t Get(Unit* u, int32_t id, int32_t a) { return CobInterpreter::Get(u->cob, id, a, 0, 0, 0); }

	// GET's PIECE_XZ is x in its high word and z in its low, whole map pixels; PIECE_Y is 16.16.
	int UG PiecePosition(void* u, int piece, double xyz[3])
	{
		if (!HasPiece(u, piece))
			return 0;
		const uint32_t xz = (uint32_t)Get(Of(u), GET_PIECE_XZ, piece);
		xyz[0] = xz >> 16;
		xyz[1] = Get(Of(u), GET_PIECE_Y, piece) / 65536.0;
		xyz[2] = xz & 0xFFFFu;
		return 1;
	}

	// As OP_EXPLODE and OP_EMIT_SFX make them (CobVm.cpp), for a piece the model has.
	void Effect(void* u, unsigned slot, int piece, int word)
	{
		if (!HasPiece(u, piece))
			return;
		CobInterpreter::Effect(Of(u)->cob, slot, piece, word, 0);
	}
	void UG Explode(void* u, int piece, int flags) { Effect(u, CobVm::VT_EXPLODE, piece, flags); }
	void UG Emit(void* u, int piece, int type) { Effect(u, CobVm::VT_EMIT_SFX, piece, type); }
	int UG GetValue(void* u, int id, int a, int b, int c, int d) { return CobInterpreter::Get(Of(u)->cob, id, a, b, c, d); }
	// SET can start the unit's Activate or Deactivate from inside this call (0x48B090): the host is
	// entered again then, as it is for anything the engine asks in the middle of a script's call.
	// What the owner's machine sends of a unit, the others take from it and do not set themselves:
	// whether it is on, and armoured (1 and 20: the engine's 0x11 message carries their byte). The
	// rest of COB's settable values no message carries, so each machine's copy sets its own.
	int UG Mine(void* u);
	void UG SetValue(void* u, int id, int value)
	{
		if ((id == 1 || id == 20) && !Mine(u))
			return;
		CobInterpreter::Effect(Of(u)->cob, CobVm::VT_SET, id, value, 0);
	}

	// The unit a COB object is the script of, and the unit of a number: null for a slot that holds
	// none, by the test the engine's own readers of a script's unit number make (0x480868..0x4808A4).
	UnitStruct* UnitOf(void* u) { return CobInterpreter::UnitOf(Of(u)->cob); }
	UnitStruct* UnitAt(int id)
	{
		const TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
		if (!ta || !ta->BeginUnitsArray_p || id <= 0 || (unsigned)id >= ta->UnitArraySlots)
			return NULL;
		UnitStruct* unit = &ta->BeginUnitsArray_p[id];
		return (unit->UnitSelected & UnitAlive_State) ? unit : NULL;
	}

	// A slot of a unit without a weapon there holds the engine's first weapon type, its "no weapon".
	// The weapon the unit's type gives slot i, from 0; null for none. The unit's own slot holds the
	// same once the engine has filled it (0x49E070), which is after it has started the unit's Create.
	const WeaponStruct* TypeWeapon(const UnitStruct* unit, int i)
	{
		const TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
		const UnitDefStruct* def = unit ? unit->UnitType : NULL;
		const WeaponStruct* weapon = NULL;
		if (!def || i < 0)
			return NULL;
		if (i < 3)
			weapon = i == 0 ? def->weapon1 : i == 1 ? def->weapon2 : def->weapon3;
#if EXTRA_WEAPONS_ENABLE
		else
			weapon = ExtraWeapons::TypeWeaponOf(unit, i);
#endif
		return weapon && weapon->ID ? weapon : NULL;
	}

	// The first unit another carries, or the next one after `c`: a list from the carrier's +0x8A
	// through each one's +0x8E. Null at its end, and where it leaves the units or the carrier.
	UnitStruct* NextCarried(const UnitStruct* carrier, const UnitStruct* c)
	{
		const TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
		UnitStruct* next = c ? c->pNextUnitInSortBucket : carrier->FirstTransportedUnit_p;
		return next && next >= ta->BeginUnitsArray_p && next < ta->BeginUnitsArray_p + ta->UnitArraySlots && next->TransporterUnit_p == carrier ? next : NULL;
	}

	int UG Armed(void* u, int slot) { return TypeWeapon(UnitOf(u), slot - 1) != NULL; }

	// The unit its order is about: a transport's passenger while the engine asks where to carry it
	// (VTOL_Pickup 0x4111B0 reads the order's +0x16 so).
	int AboutOf(const UnitStruct* unit)
	{
		const UnitOrdersStruct* order = unit ? unit->UnitOrders : NULL;
		const UnitStruct* target = order ? order->AttackTargat : NULL;
		const TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
		if (!target || target < ta->BeginUnitsArray_p || target >= ta->BeginUnitsArray_p + ta->UnitArraySlots)
			return 0;
		const int id = (int)(target - ta->BeginUnitsArray_p);
		return UnitAt(id) == target ? id : 0;
	}
	int UG About(void* u) { return AboutOf(UnitOf(u)); }

	int UG Carrier(int other)
	{
		const UnitStruct* unit = UnitAt(other);
		const UnitStruct* carrier = unit ? unit->TransporterUnit_p : NULL;
		return carrier ? carrier->UnitInGameIndex : 0;
	}

	int UG Carried(void* u, int* others, int room)
	{
		const UnitStruct* unit = UnitOf(u);
		int n = 0;
		for (const UnitStruct* c = unit ? NextCarried(unit, NULL) : NULL; c && n < room; c = NextCarried(unit, c))
			others[n++] = c->UnitInGameIndex;
		return n;
	}

	void Why(char* why, const char* format, ...);
	Unit* LuaOf(const UnitStruct* unit);
	bool Unfinished(const UnitStruct* unit);
	double Apart(const UnitStruct* a, const UnitStruct* b);

	// As OP_ATTACH and OP_DROP make them (CobVm.cpp): the carried unit keeps the piece as a signed
	// byte, -1 for out of sight, and reads the carrier's model at it every tick with no bound.
	int UG Attach(void* u, int other, int piece, char* why)
	{
		const UnitStruct* cargo = UnitAt(other);
		if (Of(u)->leaving || !cargo || piece < -1 || piece > 126 || (piece >= 0 && !HasPiece(u, piece)))
			return 0;
		if (!cargo->UnitType->bmcode)
			return Why(why, "%.31s does not move: the game carries no building", cargo->UnitType->UnitName), 0;
		CobInterpreter::Effect(Of(u)->cob, CobVm::VT_ATTACH, other, piece, 0);
		return 1;
	}
	void UG Drop(void* u, int other)
	{
		if (UnitAt(other))
			CobInterpreter::Effect(Of(u)->cob, CobVm::VT_DROP, other, 0, 0);
	}

	// ---- what a script is told of the game (LuaFacts.h) ----

	PlayerStruct* OwnerOf(const UnitStruct* unit)
	{
		TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
		return unit && unit->cOwnerID < 10 ? &ta->Players[unit->cOwnerID] : NULL;
	}

	// The scripts of a player of this machine, a person or the computer, decide for the unit.
	int UG Mine(void* u)
	{
		const PlayerStruct* owner = OwnerOf(UnitOf(u));
		return owner && (owner->My_PlayerType == Player_LocalHuman || owner->My_PlayerType == Player_LocalAI);
	}

	int UG Player(void* u, int id, LcPlayer* out)
	{
		const UnitStruct* unit = UnitOf(u);
		return unit && unit->cOwnerID < 10 && LuaFacts::Player(id ? id - 1 : unit->cOwnerID, out, unit->cOwnerID);
	}

	void PlaceOf(const UnitStruct* unit, int raw[3])
	{
		raw[0] = unit->XPos << 16 | unit->XPos__;
		raw[1] = unit->ZPos << 16 | unit->ZPos__;       // the height
		raw[2] = unit->YPos << 16 | unit->YPos__;
	}

	// The unit's place, heading and velocity; of another unit, when the unit's owner sees it. The
	// velocity is what the place changed by in the last tick (LuaUnits::Tick), whatever moved the
	// unit: its own drive, a transport, a blast. Of a unit without a Lua script it is what its mover
	// goes at (+0x08, 65536 a map pixel, a tick), or its carrier's.
	int UG Place(void* u, int other, double xyz[3], double* heading, double velocity[3])
	{
		const UnitStruct* unit = UnitOf(u);
		int raw[3];
		if (other)
		{
			UnitStruct* seen = UnitAt(other);
			PlayerStruct* owner = OwnerOf(unit);
			if (!seen || !owner || (seen->cOwnerID != unit->cOwnerID && !CheckUnitInPlayerLOS(owner, seen)))
				return 0;
			unit = seen;
		}
		if (!unit)
			return 0;
		PlaceOf(unit, raw);
		const UnitStruct* goes = unit->TransporterUnit_p && !LuaOf(unit) ? unit->TransporterUnit_p : unit;
		const Unit* counted = LuaOf(goes);
		for (int i = 0; i < 3; i++)
		{
			xyz[i] = raw[i] / 65536.0;
			if (velocity)
				velocity[i] = (counted ? counted->moved[i] : goes->Mover ? goes->Mover->Velocity[i] : 0) / 65536.0 * 30;
		}
		if (heading)
		{   // 0 towards +z and 90 towards +x, as unit:AngleTo counts: the engine's word is half a turn on
			// from that (a unit as it is made faces +z with 0x8000; one that goes towards +x and +z
			// alike has 0xA059) [MEASURED 2026-12-22, checks/reads.lua]
			*heading = (short)(unit->Turn.Y - 0x8000) * 360.0 / 65536.0;
		}
		return 1;
	}

	int AboutOf(const UnitStruct* unit);
	int OrderOf(const UnitStruct* unit, UgOrder* out)
	{
		const UnitOrdersStruct* order = unit ? unit->UnitOrders : NULL;
		const COBHandle* begin = COBSciptHandler_Begin ? *COBSciptHandler_Begin : NULL;
		const COBHandle* end = COBSciptHandler_End ? *COBSciptHandler_End : NULL;
		if (!order || !begin || end <= begin || order->COBHandler_index >= end - begin)
			return 0;
		const char* name = begin[order->COBHandler_index].displayName;
		strncpy_s(out->kind, name ? name : "", _TRUNCATE);
		out->unit = AboutOf(unit);
		out->x = (order->Pos.X << 16 | order->Pos.x_) / 65536.0;
		out->y = (order->Pos.Z << 16 | order->Pos.z_) / 65536.0;
		out->z = (order->Pos.Y << 16 | order->Pos.y_) / 65536.0;
		return 1;
	}
	int UG Order(void* u, UgOrder* out) { return OrderOf(UnitOf(u), out); }
	int UG OrderOfUnit(int other, UgOrder* out) { return OrderOf(UnitAt(other), out); }

	int UG Other(void* u, int id, LcUnit* out)
	{
		UnitStruct* seen = id ? UnitAt(id) : UnitOf(u);
		return seen && LuaFacts::Unit(seen, OwnerOf(UnitOf(u)), out);
	}
	int UG GetOf(int other, int id, int* value)
	{
		const UnitStruct* unit = UnitAt(other);
		if (!unit || !unit->UnkPTR2)
			return 0;
		*value = CobInterpreter::Get(unit->UnkPTR2, id, 0, 0, 0, 0);
		return 1;
	}

	double UG WaterLevel() { return (*TAmainStruct_PtrPtr)->SeaLevel; }

	int UG Aboard(int host, int other, int* piece, int* flies)
	{
		const UnitStruct* unit = UnitAt(host);
		const UnitStruct* carried = UnitAt(other);
		if (!unit || !carried || carried->TransporterUnit_p != unit)
			return 0;
		*piece = carried->CarrierPiece;
		*flies = carried->UnitType && (carried->UnitType->UnitTypeMask_0 & canfly) != 0;
		return 1;
	}

	// A start's result, to the engine's object that waits for it (0x4B19D0, RETURN's call).
	void UG Answer(void* u, unsigned callback, int value)
	{
		SCRIPT_TRACE(Done(Of(u)->cob, callback, value));
		void* object = reinterpret_cast<void*>(callback);
		reinterpret_cast<DoneFn>(Slot(object, 0))(object, value);
	}

	// ---- units by a filter, and what they tell each other (host.h) ----

	int UG PlayerOf(int id)
	{
		const UnitStruct* unit = UnitAt(id);
		return unit && unit->cOwnerID < 10 ? unit->cOwnerID : -1;
	}

	// A player's own stretch of the unit array, where it gives one that lies inside the array; else
	// all of it.
	void StretchOf(const PlayerStruct& player, int* first, int* last)
	{
		const int slots = (int)(*TAmainStruct_PtrPtr)->UnitArraySlots;
		*first = player.UnitsIndex_Begin;
		*last = player.UnitsIndex_End;
		if (*first < 1 || *last < *first || *last >= slots)
		{
			*first = 1;
			*last = slots - 1;
		}
	}

	// The engine's categories: a sorted array of { name, mask } from *0x51E6B4 to *0x51E6B8, a mask
	// one bit a unit type by the type's row (docs/engine-map/units.md, the unit-category map). Read
	// only: the engine's own lookup 0x488C50 adds a name it does not find. The masks are as long as
	// the engine made them: its `push` at 0x488CC2, 0x40 bytes unless LimitCrack has raised it.
	struct Category
	{
		const uint32_t* mask;       // null: there is no such category, and no type is in it
		unsigned types;             // how many the mask has a bit for
		bool Has(const UnitDefStruct* def) const { return mask && def->UnitTypeID < types && ((mask[def->UnitTypeID >> 5] >> (def->UnitTypeID & 31)) & 1); }
	};
	Category CategoryNamed(const char* name)
	{
		struct Entry { const char* name; const uint32_t* mask; };
		const Entry* at = *reinterpret_cast<const Entry* const*>(0x51E6B4);
		const Entry* end = *reinterpret_cast<const Entry* const*>(0x51E6B8);
		const unsigned char* push = reinterpret_cast<const unsigned char*>(0x488CC2);
		const unsigned bytes = push[0] == 0x68 ? *reinterpret_cast<const uint32_t*>(push + 1) : 0x40;
		if (at && end >= at && (size_t)(end - at) <= 4096)
			for (; at < end; at++)
				if (at->name && at->mask && !_stricmp(at->name, name))
					return { at->mask, bytes * 8 };
		return { NULL, 0 };
	}

	// What a player's units are to another player: an ally is one the first counts as one, as its
	// units' own fire goes by.
	int OwnerBit(int mine, int theirs)
	{
		const TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
		if (theirs >= 10)
			return 0;
		return mine == theirs ? UG_OWNER_ME : ta->Players[mine].AllyFlagAry[(BYTE)ta->Players[theirs].PlayerAryIndex] ? UG_OWNER_ALLY : UG_OWNER_ENEMY;
	}

	// All of the filter but its category. near_: the unit it measures from, if it does.
	bool PassesFilter(const UnitStruct* from, const UnitStruct* other, const UgFilter* f, const UnitStruct* near_)
	{
		if (!other || !other->UnitType || !(OwnerBit(from->cOwnerID, other->cOwnerID) & (f->owners ? f->owners : UG_OWNER_ME)))
			return false;
		if (f->name[0] && _strnicmp(f->name, other->UnitType->UnitName, sizeof other->UnitType->UnitName))
			return false;
		if (f->builtBy && s_builtBy[(uint16_t)other->UnitInGameIndex] != f->builtBy)
			return false;
		return f->within < 0 || (near_ && Apart(near_, other) <= (double)f->within * f->within);
	}

	int UG Passes(int from, int other, const UgFilter* f)
	{
		const UnitStruct* unit = UnitAt(from);
		const UnitStruct* asked = UnitAt(other);
		return unit && unit->cOwnerID < 10 && PassesFilter(unit, asked, f, UnitAt(f->near_)) && (!f->category[0] || CategoryNamed(f->category).Has(asked->UnitType));
	}

	int UG Units(int from, const UgFilter* f, int* ids, int room)
	{
		struct Found { int id; double far2; };
		static std::vector<Found> found;
		const UnitStruct* unit = UnitAt(from);
		const UnitStruct* near_ = UnitAt(f->near_);
		TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
		if (!unit || unit->cOwnerID >= 10 || (f->near_ && !near_))
			return 0;
		const Category category = f->category[0] ? CategoryNamed(f->category) : Category();
		found.clear();
		for (int p = 0; p < 10; p++)
		{
			const int is = OwnerBit(unit->cOwnerID, p);
			if (!(is & (f->owners ? f->owners : UG_OWNER_ME)))
				continue;
			int first, last;
			StretchOf(ta->Players[p], &first, &last);
			for (int id = first; id <= last; id++)
			{
				UnitStruct* other = UnitAt(id);
				if (!other || other->cOwnerID != p || !PassesFilter(unit, other, f, near_) || (f->category[0] && !category.Has(other->UnitType)))
					continue;
				if (is == UG_OWNER_ENEMY && !CheckUnitInPlayerLOS(&ta->Players[unit->cOwnerID], other))
					continue;
				found.push_back({ id, near_ ? Apart(near_, other) : 0 });
			}
		}
		std::sort(found.begin(), found.end(), [](const Found& a, const Found& b) { return a.far2 < b.far2 || (a.far2 == b.far2 && a.id < b.id); });
		for (int i = 0; i < (int)found.size() && i < room; i++)
			ids[i] = found[i].id;
		return (int)found.size();
	}

	// A message for units with a COB script, whose function Msg_NAME it starts, as the engine starts
	// theirs. A Lua unit's own go through the host.
	void UG Tell(int from, int to, const UgFilter* f, const char* name, const int* values, int count)
	{
		typedef int (__thiscall *StartFn)(void* cob, const char* name, void* callback, int now, int argc, int a0, int a1, int a2, int a3);
		typedef int (__thiscall *IndexFn)(void* cob, const char* name);
		const StartFn StartNamed = reinterpret_cast<StartFn>(0x004B0A70u);
		const IndexFn IndexOf = reinterpret_cast<IndexFn>(0x004B07C0u);         // -1: the script has none of that name
		const UnitStruct* unit = UnitAt(from);
		const TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
		char function[48];
		_snprintf_s(function, _TRUNCATE, "Msg_%s", name);
		int a[4] = { 0, 0, 0, 0 };
		for (int i = 0; i < count && i < 4; i++)
			a[i] = values[i];
		const Category category = f && f->category[0] ? CategoryNamed(f->category) : Category();
		const UnitStruct* near_ = f ? UnitAt(f->near_) : NULL;
		if (!unit || unit->cOwnerID >= 10)
			return;
		for (int id = to ? to : 1, last = to ? to : (int)ta->UnitArraySlots - 1; id <= last; id++)
		{
			const UnitStruct* other = UnitAt(id);
			if (!other || !other->UnkPTR2 || LuaOf(other) || Unfinished(other) || (f && (!PassesFilter(unit, other, f, near_) || (f->category[0] && !category.Has(other->UnitType)))))
				continue;
			if (IndexOf(other->UnkPTR2, function) >= 0)
				StartNamed(other->UnkPTR2, function, NULL, 0, count < 4 ? count : 4, a[0], a[1], a[2], a[3]);
		}
	}

	// One message of the host's in the engine's chat messages, which TADR's others ride too
	// (ChatHijackIds.h): 65 bytes each, an empty chat text and then our own. A message is up to
	// UG_MESSAGE bytes, so up to four of these, numbered; the engine's queue is the reliable one
	// (0x451DF0 through 0x461990), and a receiver takes a message only whole and in order.
#pragma pack(push, 1)
	struct TalkPacket
	{
		uint8_t chat, empty, id;
		uint8_t sequence;                       // of the sending machine's messages
		uint8_t fragment, fragments, size;      // which of how many, and its bytes
		uint8_t bytes[57];
		uint8_t trailingZero;
	};
#pragma pack(pop)
	static_assert(sizeof(TalkPacket) == 65, "the engine's chat message");
	const int kPart = sizeof(((TalkPacket*)0)->bytes);
	const int kFragments = (UG_MESSAGE + kPart - 1) / kPart;

	bool Decides(const PlayerStruct& player)
	{
		return player.PlayerActive && (player.My_PlayerType == Player_LocalHuman || player.My_PlayerType == Player_LocalAI);
	}

	// What units sent from their Create, which the engine starts (0x4860AA) before it sends the others
	// that there is such a unit (0x486115): each goes out at its unit's first tick. A shared value set
	// again before that is not sent late over the newer one.
	struct Held { const Unit* unit; int player; std::vector<unsigned char> bytes; };
	std::vector<Held> s_held;

	void Unhold(const Unit* u)
	{
		s_held.erase(std::remove_if(s_held.begin(), s_held.end(), [u](const Held& h) { return h.unit == u; }), s_held.end());
	}

	void UG Send(void* u, const unsigned char* bytes, int size)
	{
		static uint8_t sequence;
		const UnitStruct* unit = UnitOf(u);
		const TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
		if (!LuaUnits::Networked() || !unit || unit->cOwnerID >= 10 || size <= 0 || size > UG_MESSAGE || (DataShare && DataShare->PlayingDemo))
			return;
		const PlayerStruct& owner = ta->Players[unit->cOwnerID];
		if (!Decides(owner) || !owner.DirectPlayID)
			return;
		const int player = unit->cOwnerID;
		if (!s_held.empty())
			s_held.erase(std::remove_if(s_held.begin(), s_held.end(), [=](const Held& h)
				{ return h.player == player && UgHostReplaces(bytes, (size_t)size, h.bytes.data(), h.bytes.size()); }), s_held.end());
		if (!Of(u)->ticked)
		{
			try { s_held.push_back({ Of(u), player, std::vector<unsigned char>(bytes, bytes + size) }); }
			catch (const std::bad_alloc&) {}
			return;
		}
		TalkPacket packet = {};
		packet.chat = 5;
		packet.id = ChatHijackId::LuaUnitMessage;
		packet.sequence = ++sequence;
		packet.fragments = (uint8_t)((size + kPart - 1) / kPart);
		for (int at = 0; at < size; at += kPart, packet.fragment++)
		{
			packet.size = (uint8_t)(size - at < kPart ? size - at : kPart);
			memset(packet.bytes, 0, sizeof packet.bytes);
			memcpy(packet.bytes, bytes + at, packet.size);
			HAPI_BroadcastMessage(owner.DirectPlayID, reinterpret_cast<const char*>(&packet), sizeof packet);
		}
	}

	// What each machine has sent so far of a message in several parts.
	struct Partial { unsigned sender; uint8_t sequence, next, fragments; int size; unsigned char bytes[UG_MESSAGE + 64]; };
	Partial s_partial[16];

	// On the game thread, in the engine's own handling of a chat message. A message is taken for a
	// unit only from the machine that decides for it: the unit's owner as this machine knows it, by
	// its DirectPlay id; in a recording, from the player the recording is played through.
	void Receive(unsigned fromDpid, const void* buffer)
	{
		const TalkPacket& packet = *static_cast<const TalkPacket*>(buffer);
		const TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
		if (!UgHostStarted() || !fromDpid || !packet.fragments || packet.fragments > kFragments || packet.fragment >= packet.fragments
			|| !packet.size || packet.size > kPart)
			return;
		Partial* p = NULL;
		for (Partial& each : s_partial)
			if (each.sender == fromDpid || (!p && !each.sender))
			{
				p = &each;
				if (each.sender == fromDpid)
					break;
			}
		if (!p)
			return;                             // more senders than a game has players
		if (!packet.fragment)
		{
			p->sender = fromDpid;
			p->sequence = packet.sequence;
			p->fragments = packet.fragments;
			p->next = 0;
			p->size = 0;
		}
		if (p->sender != fromDpid || p->sequence != packet.sequence || p->fragments != packet.fragments || p->next != packet.fragment)
		{
			p->fragments = 0;                   // a part is missing: the message is dropped
			return;
		}
		memcpy(p->bytes + p->size, packet.bytes, packet.size);
		p->size += packet.size;
		if (++p->next < p->fragments)
			return;
		p->fragments = 0;
		if (p->size > UG_MESSAGE)
			return;
		const UnitStruct* unit = UnitAt(UgHostSender(p->bytes, (size_t)p->size));
		if (!unit || unit->cOwnerID >= 10)
			return;
		const PlayerStruct& owner = ta->Players[unit->cOwnerID];
		const bool replay = DataShare && DataShare->PlayingDemo;
		if (!owner.PlayerActive || (!replay && Decides(owner)))
			return;
		if ((unsigned)owner.DirectPlayID != fromDpid)
		{
			const PlayerStruct* sender = replay ? FindPlayerByDPID(fromDpid) : NULL;
			if (!sender || !TenPlayerReplay_IsFunnelPlayer(sender))
				return;
		}
		UgHostReceive(p->bytes, (size_t)p->size);
		InterlockedExchange(&LuaUnits::g_news, 1);
	}

	// ---- the engine's unit check ----
	// In a network game's room each machine sends, for every unit type, a value made of the type's
	// files (0x42A610: its .cob, its .gui files and its download .tdf, then the weapons' value), and
	// a type whose value differs between two players is left out of the game for all of them
	// (docs/engine-map/network.md, the unit sync). A type with a Lua script in the archives has one
	// two more things in its value: its own script, and every other .lua file the archives hold under
	// scripts\ that is no unit's script, by path and bytes: all a script can include (T_Include in
	// host.c refuses the rest). So a type
	// whose script differs between two players is left out as one whose .cob differs is, and players
	// whose shared Lua files differ in anything lose every type that runs Lua.
	const DWORD VA_CHECK_STORE = 0x0042A816u;       // mov [ebx+0x142], esi: the value's last store, the array open for writing
	const BYTE kCheckStore[] = { 0x89, 0xB3, 0x42, 0x01, 0x00, 0x00 };
	std::unique_ptr<InlineSingleHook> s_checkHook;
	uint32_t s_library;                             // of every .lua in the archives; 0: not made yet

	// A file by its path and its bytes; 0 for one the archives have not. FNV-1a, 64 bits folded to
	// 32, and not the engine's own sum of a file (0x4B6BA0: four sums of a byte each, which two
	// files that differ by a few bytes moved can share).
	uint32_t FileValue(char* path)
	{
		unsigned size = 0;
		unsigned char* data = static_cast<unsigned char*>(LuaFacts::ReadArchived(path, &size));
		if (!data)
			return 0;
		_strlwr_s(path, strlen(path) + 1);
		uint64_t h = 14695981039346656037ull;
		for (const char* c = path; ; c++)           // the path and its end, then the bytes
		{
			h = (h ^ (unsigned char)*c) * 1099511628211ull;
			if (!*c)
				break;
		}
		for (unsigned i = 0; i < size; i++)
			h = (h ^ data[i]) * 1099511628211ull;
		CobInterpreter::FreeFile(data);
		return ((uint32_t)h ^ (uint32_t)(h >> 32)) | 1;
	}

	std::set<std::string> s_counted;                // the paths: two archives can hold one, and the game reads the first's

	void EachScript(const char* file, int depth)
	{
		const char* dot = strrchr(file, '.');
		char path[160];
		if (!dot || _stricmp(dot, ".lua") || (!depth && UnitsOwn(strrchr(file, '\\') + 1)) || _snprintf_s(path, _TRUNCATE, "%s", file) < 0)
			return;
		_strlwr_s(path);
		// in no order: the archives list their files as they hold them
		if (s_counted.insert(path).second)
			s_library += FileValue(path);
	}

	uint32_t Library()
	{
		if (!s_library)
		{
			LuaFacts::EachArchived(kScriptsFolder, UG_FOLDERS, EachScript);
			if (!s_library)
				s_library = 1;                      // none of them, or they cancel
			IDDrawSurface::OutptFmtTxt("[Units] the unit check counts %u shared Lua files of the archives (%08X) in every type that has a Lua script",
				(unsigned)s_counted.size(), s_library);
			s_counted.clear();
		}
		return s_library;
	}

	// esi: the value about to be stored for the type at ebx.
	int __stdcall CheckValue(PInlineX86StackBuffer regs)
	{
		const UnitDefStruct* def = reinterpret_cast<const UnitDefStruct*>(regs->Ebx);
		char path[64];
		if (!def || _snprintf_s(path, _TRUNCATE, "%.20s\\%.31s.lua", kScriptsFolder, def->UnitName) < 0)
			return 0;
		const uint32_t own = FileValue(path);
		if (!own)
			return 0;
		regs->Esi ^= own ^ _rotl(Library(), 7);
		if (!regs->Esi)
			regs->Esi = 1;                          // 0 is "not made yet" to the engine, which would compare nothing
		return 0;
	}

	// ---- a unit's weapons ----------------------------------------------------------------------
	// The engine's own functions for a slot's target, which take the slot's number: ExtraWeapons.cpp
	// stands at each of them and serves a slot past the third.
	typedef void (__stdcall *SetTargetFn)(UnitStruct* unit, UnitStruct* target, int index);
	typedef void (__stdcall *SetSpotFn)(UnitStruct* unit, const int* at, int index);
	typedef void (__stdcall *ClearTargetFn)(UnitStruct* unit, int index);
	typedef int  (__stdcall *CanEngageFn)(UnitStruct* unit, UnitStruct* target, DWORD index);
	typedef int  (__stdcall *ReachFn)(UnitStruct* unit, int* from, int* to, DWORD index);
	const DWORD VA_SET_TARGET = 0x0048A060u, VA_SET_TARGET_END = 0x0048A090u, VA_SET_SPOT = 0x0048A0A0u, VA_CLEAR_TARGET = 0x0048A0F0u, VA_CAN_ENGAGE = 0x0049ABB0u,
		VA_REACH = 0x0049AA80u, VA_FIRE_READY = 0x0049E419u, VA_NEXT_SLOT = 0x0049E541u;
	const BYTE kFireReady[] = { 0xBA, 0x01, 0x00, 0x00, 0x00 };                             // mov edx,1: the slot may fire
	const BYTE kSetTarget[] = { 0x8B, 0x44, 0x24, 0x0C, 0x8B, 0x54, 0x24, 0x08 };           // mov eax,[esp+0xC]; mov edx,[esp+8]
	const int kQuietTicks = 15;         // a weapon whose script chose no target is not asked again for half a second
	std::unique_ptr<InlineSingleHook> s_fireHook, s_targetHook;
	bool s_setting;                     // the target being set is the script's own

	bool MoreWeapons()
	{
#if EXTRA_WEAPONS_ENABLE
		return ExtraWeapons::Installed();
#else
		return false;
#endif
	}

	// Slot `i` of the unit, from 0; null past the unit's last.
	UnitWeaponSlot* SlotAt(UnitStruct* unit, int i)
	{
		return unit ? ExtraWeapons::Slot(unit, i) : NULL;
	}

	// The slot's weapon; null for an empty slot, which holds the engine's empty weapon type, the one of
	// ID 0. Its place tells nothing: Total Mayhem's exe keeps the weapon types outside the main block.
	const WeaponStruct* WeaponAt(UnitStruct* unit, int i)
	{
		const UnitWeaponSlot* s = SlotAt(unit, i);
		return s && (s->Flags & UWS_Present) && s->Weapon && s->Weapon->ID ? s->Weapon : NULL;
	}

	int* PlaceIn(UnitStruct* unit) { return reinterpret_cast<int*>(&unit->XPos__); }

	// How far apart two units are on the map, in map pixels, squared.
	double Apart(const UnitStruct* a, const UnitStruct* b)
	{
		const double dx = (double)a->XPos - b->XPos, dz = (double)a->YPos - b->YPos;
		return dx * dx + dz * dz;
	}

	// The unit of that number when slot i's weapon can shoot at it now: it lives, the unit's owner
	// sees it, the weapon may engage its kind (0x49ABB0) and reaches it from here (0x49AA80).
	bool Reaches(UnitStruct* unit, UnitStruct* target, int i)
	{
		return WeaponAt(unit, i) && reinterpret_cast<CanEngageFn>(VA_CAN_ENGAGE)(unit, target, (DWORD)i)
			&& reinterpret_cast<ReachFn>(VA_REACH)(unit, PlaceIn(unit), PlaceIn(target), (DWORD)i);
	}
	UnitStruct* Hittable(UnitStruct* unit, int other, int i)
	{
		UnitStruct* target = UnitAt(other);
		PlayerStruct* owner = OwnerOf(unit);
		return target && target != unit && owner && CheckUnitInPlayerLOS(owner, target) && Reaches(unit, target, i) ? target : NULL;
	}

	// Whether slot i's weapon can shoot at the map's point now: not one for aircraft alone, as the
	// attack order asks (0x43F17E), and the point on the map and within reach. `at` is then the point
	// as the engine reads it from a slot: on the ground, or on the sea over it (0x48A206..0x48A256).
	bool SpotHittable(UnitStruct* unit, const Unit::Spot& spot, int i, int at[3])
	{
		const TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
		const WeaponStruct* weapon = WeaponAt(unit, i);
		if (!weapon || (weapon->WeaponTypeMask & WTM_ToAirWeapon))
			return false;
		at[0] = spot.x * 65536;
		at[1] = 0;
		at[2] = spot.z * 65536;
		const int ground = GetPosHeight(reinterpret_cast<Position_Dword*>(at));
		if (ground < 0)                         // off the map
			return false;
		at[1] = (ground > ta->SeaLevel ? ground : ta->SeaLevel) * 65536;
		return reinterpret_cast<ReachFn>(VA_REACH)(unit, PlaceIn(unit), at, (DWORD)i) != 0;
	}

	// The units of the sides the unit's owner is not allied with that the owner sees, within `range`
	// map pixels (-1: any) and, with a slot, that its weapon can hit: nearest first into ids, after
	// `first` if there is one. How many are in ids: the weapon is asked of no more than fill it.
	int Seen(UnitStruct* unit, int range, int slot, int first, int* ids, int room)
	{
		struct Found { int id; double far2; };
		static Found found[UG_UNIT_IDS / 8];
		const TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
		PlayerStruct* owner = OwnerOf(unit);
		int n = 0, out = 0;
		if (!ta || !owner || !ta->BeginUnitsArray_p)
			return 0;
		if (first && room > 0)
			ids[out++] = first;
		for (int p = 0; p < 10; p++)
		{
			const PlayerStruct& theirs = ta->Players[p];
			if (&theirs == owner || owner->AllyFlagAry[(BYTE)theirs.PlayerAryIndex])
				continue;
			int from, to;
			StretchOf(theirs, &from, &to);
			for (int id = from; id <= to && n < (int)_countof(found); id++)
			{
				UnitStruct* other = &ta->BeginUnitsArray_p[id];
				if (!(other->UnitSelected & UnitAlive_State) || other == unit || id == first || other->cOwnerID != p)
					continue;
				const double far2 = Apart(unit, other);
				if (range >= 0 && far2 > (double)range * range)
					continue;
				if (!CheckUnitInPlayerLOS(owner, other))
					continue;
				found[n].id = id;
				found[n++].far2 = far2;
			}
		}
		std::sort(found, found + n, [](const Found& a, const Found& b) { return a.far2 < b.far2 || (a.far2 == b.far2 && a.id < b.id); });
		for (int i = 0; i < n && out < room; i++)
			if (slot < 0 || Reaches(unit, &ta->BeginUnitsArray_p[found[i].id], slot))
				ids[out++] = found[i].id;
		return out;
	}

	int UG WeaponName(void* u, int slot, char name[32])
	{
		const WeaponStruct* w = TypeWeapon(UnitOf(u), slot - 1);
		if (!w)
			return 0;
		strncpy_s(name, 32, w->WeaponName, _TRUNCATE);
		_strupr_s(name, 32);
		return 1;
	}

	int UG WeaponTarget(void* u, int slot, int* other, double xyz[3])
	{
		UnitStruct* unit = UnitOf(u);
		const UnitWeaponSlot* s = SlotAt(unit, slot - 1);
		if (!s || !WeaponAt(unit, slot - 1))
			return 0;
		if (s->TargetSpot == 0x8000u)
		{
			if (!s->Target || !UnitAt(s->Target))
				return 0;
			*other = s->Target;
			return 1;
		}
		int at[3] = { (int)s->Target << 16, 0, (s->TargetSpot == 0x8001u ? -0x8000 : (short)s->TargetSpot) << 16 };
		xyz[0] = s->Target;
		xyz[2] = at[2] >> 16;
		xyz[1] = GetPosHeight(reinterpret_cast<Position_Dword*>(at));
		return 2;
	}

	int UG WeaponReload(void* u, int slot, int* stock)
	{
		UnitStruct* unit = UnitOf(u);
		const WeaponStruct* w = WeaponAt(unit, slot - 1);
		if (!w)
			return -1;
		const UnitWeaponSlot* s = SlotAt(unit, slot - 1);
		*stock = (w->WeaponTypeMask & WTM_Stockpile) ? s->Stockpile : -1;
		return s->Reload;
	}

	bool SpotOf(const double* xz, Unit::Spot* spot)
	{
		if (!(xz[0] >= 0 && xz[1] >= 0 && xz[0] < 32768 && xz[1] < 32768))      // a slot keeps 16 bits of each
			return false;
		spot->set = true;
		spot->x = (short)xz[0];
		spot->z = (short)xz[1];
		return true;
	}

	int UG WeaponCanHit(void* u, int slot, int other, const double* xz)
	{
		UnitStruct* unit = UnitOf(u);
		Unit::Spot spot;
		int at[3];
		if (xz)
			return unit && SpotOf(xz, &spot) && SpotHittable(unit, spot, slot - 1, at);
		return unit && Hittable(unit, other, slot - 1) != NULL;
	}

	// The slot's target through the engine's own setter, past what stands at it for the script.
	void Aim(UnitStruct* unit, UnitStruct* target, int i)
	{
		const UnitWeaponSlot* s = SlotAt(unit, i);
		if (s && s->TargetSpot == 0x8000u && s->Target == (WORD)target->UnitInGameIndex)
			return;
		s_setting = true;
		reinterpret_cast<SetTargetFn>(VA_SET_TARGET)(unit, target, i);
		s_setting = false;
	}

	void AimAt(UnitStruct* unit, const int at[3], int i)
	{
		const UnitWeaponSlot* s = SlotAt(unit, i);
		if (s && s->Target == (WORD)(at[0] >> 16) && s->TargetSpot == (WORD)(at[2] >> 16))
			return;
		reinterpret_cast<SetSpotFn>(VA_SET_SPOT)(unit, at, i);
	}

	// The engine's Paralyze order (0x402D10) takes the unit's weapons from the weapon scan and clears
	// their targets, once, and holds the orders behind it; no other code of the engine looks at the bit
	// it sets. So nothing here gives the unit a target, an order or a step of a build while it is set.
	bool Paralysed(const UnitStruct* unit) { return (unit->cIsCloaked & 0x10) != 0; }

	bool Unfinished(const UnitStruct* unit) { return unit->Nanoframe != 0.0f; }

	bool FightsAboard(const UnitStruct* unit);

	// The engine keeps such a unit from shooting by leaving its weapons out of the weapon scan alone
	// (a frame at 0x408A0F, a carried unit at 0x402FFE, but for one an air base carries: 0x48AD19): its
	// weapon loop (0x49E1A0) shoots at whatever target a slot has. So a slot gets none of the script's
	// meanwhile, and does not go back to the scan. One that fights aboard is as silent as its host (Extensions).
	bool Silent(const UnitStruct* unit)
	{
		const UnitStruct* carrier = unit->TransporterUnit_p;
		if (Paralysed(unit) || Unfinished(unit))
			return true;
		if (!carrier)
			return false;
		return FightsAboard(unit) ? Paralysed(carrier) : !(carrier->UnitType && (carrier->UnitType->UnitTypeMask_0 & isairbase));
	}

	int UG WeaponPrefer(void* u, int slot, int other, const double* xz)
	{
		UnitStruct* unit = UnitOf(u);
		const int i = slot - 1;
		if (!unit || !WeaponAt(unit, i) || i >= UG_WEAPONS)
			return 0;
		if (xz)
		{
			Unit::Spot spot;
			int at[3];
			if (!SpotOf(xz, &spot) || !SpotHittable(unit, spot, i, at))
				return 0;
			Of(u)->prefer[i] = 0;
			Of(u)->spot[i] = spot;
			if (!Silent(unit))
				AimAt(unit, at, i);
			return 1;
		}
		if (!other)
		{
			Of(u)->prefer[i] = 0;
			Of(u)->spot[i].set = false;
			return 1;
		}
		UnitStruct* target = Hittable(unit, other, i);
		if (!target)
			return 0;
		Of(u)->prefer[i] = other;
		Of(u)->spot[i].set = false;
		if (!Silent(unit))
			Aim(unit, target, i);           // else as soon as it is not (Hold)
		return 1;
	}

	// The slot without a target, and the weapon scan's to give one again. An order holds a slot by
	// taking it from the scan (0x4898B0 clears UWS_MayAcquire: a tower's standing guard 0x4021F0
	// and an attack order do for slot 0) and then waits for what its own target does; a slot the
	// script emptied under it would wait with it. So the slot goes back to the scan, as 0x489800
	// gives it back (0x489844), and the order finds its way from its next event.
	void Untarget(UnitStruct* unit, int i)
	{
		UnitWeaponSlot* s = SlotAt(unit, i);
		if (!s || !(s->Flags & UWS_Present))
			return;
		reinterpret_cast<ClearTargetFn>(VA_CLEAR_TARGET)(unit, i);
		if (!Silent(unit))
			s->Flags |= UWS_MayAcquire;
	}

	void UG WeaponClear(void* u, int slot)
	{
		UnitStruct* unit = UnitOf(u);
		const int i = slot - 1;
		if (!unit || !WeaponAt(unit, i) || i >= UG_WEAPONS)
			return;
		Of(u)->prefer[i] = Of(u)->chosen[i] = Of(u)->offered[i] = 0;
		Of(u)->quiet[i] = 0;
		Of(u)->spot[i].set = false;
		Untarget(unit, i);
	}

	// The targets the script asked for, kept on them while the weapons can hit them: once a tick.
	void Hold(Unit* u, UnitStruct* unit)
	{
		if (Silent(unit))
			return;
		for (int i = 0; i < UG_WEAPONS; i++)
			if (u->prefer[i])
			{
				UnitStruct* target = Hittable(unit, u->prefer[i], i);
				if (target)
					Aim(unit, target, i);
				else
					u->prefer[i] = 0;
			}
			else if (u->spot[i].set)
			{
				int at[3];
				if (SpotHittable(unit, u->spot[i], i, at))
					AimAt(unit, at, i);
				else
				{   // the engine drops a dead unit from a slot, and a point never
					u->spot[i].set = false;
					Untarget(unit, i);
				}
			}
	}


	// ---- building on a unit's pieces: the bays -------------------------------------------------
	//
	// The engine's own functions, called from here for each build of a unit, where its factory
	// order BuildingBuild (0x402640) calls them for the one build it runs (engine map, orders.md):
	//   0x43E060  a piece's place on the map (stdcall: out, the unit, the piece; it returns out)
	//   0x485F50  makes a unit (UNITS_CreateUnit: the factory gives it unfinished, state 1, 0x4028EA)
	//   0x48AAC0  puts a unit on a carrier's piece, or takes it off (carrier null, piece -1)
	//   0x43ADC0  appends an order: the frame's GETBUILT, about its builder (0x4029A5)
	//   0x41BA60  one build step: charges the builder, raises the frame, and finishes it
	//   0x489BB0  damage: 30000 of kind 9 ends a cancelled frame (0x402701)
	//   0x48B090  a unit's state bits: 1 on, 8 building, which start its scripts and go to the peers
	//   0x41C150  the build menu's labels again, when the menu shows this unit
	//   0x43E400, 0x4720D0  the nano spray: from the unit's nano piece to the frame's bounds (0x402A1C..0x402ABD)
	//   0x47DFC0  whether a movement class can stand on a rectangle of map squares: 0 when it cannot
	//   0x48A9F0  puts a unit at a place
	typedef int* (__stdcall *PiecePlaceFn)(int out[3], UnitStruct* unit, int piece);     // x, the height, z: 65536 a map pixel
	typedef int (__stdcall *AttachFn)(UnitStruct* unit, UnitStruct* carrier, int piece, int how);
	typedef void* (__stdcall *AppendOrderFn)(int action, int shift, UnitStruct* unit, UnitStruct* about, void* point, int type, int amount);
	typedef void (__thiscall *ActionNamedFn)(int* out, const char* name);
	typedef int (__stdcall *BuildStepFn)(UnitStruct* builder, UnitStruct* frame, float amount);
	typedef void (__stdcall *DamageFn)(UnitStruct* from, UnitStruct* to, int damage, int kind, int more);
	typedef void (__thiscall *StateBitsFn)(UnitStruct* unit, int bits, int on);
	typedef void (__stdcall *RelabelFn)(UnitStruct* unit);
	typedef void (__stdcall *NanoFromFn)(UnitStruct* unit, int out[3]);
	typedef void (__stdcall *SprayFn)(int* from, int* box, int kind);
	typedef int (__stdcall *CanStandFn)(unsigned long movementClass, int x, int z, int w, int h);
	typedef void (__stdcall *PlaceFn)(UnitStruct* unit, int x, int y, int z, int layer);
	typedef int (__stdcall *QueuedCountFn)(UnitStruct* unit, int type);
	typedef void (__stdcall *QueueFn)(const char* name, UnitStruct* unit, int amount);
	typedef void (__thiscall *FreeSlotsFn)(UnitStruct* unit, int slot);
	const DWORD VA_PIECE_PLACE = 0x0043E060u, VA_ATTACH = 0x0048AAC0u, VA_APPEND_ORDER = 0x0043ADC0u, VA_ACTION_NAMED = 0x00438760u,
	            VA_BUILD_STEP = 0x0041BA60u, VA_DAMAGE = 0x00489BB0u, VA_STATE_BITS = 0x0048B090u, VA_RELABEL = 0x0041C150u,
	            VA_NANO_FROM = 0x0043E400u, VA_SPRAY = 0x004720D0u, VA_CAN_STAND = 0x0047DFC0u, VA_PLACE = 0x0048A9F0u,
	            VA_QUEUED_COUNT = 0x00439D80u, VA_QUEUE = 0x00419B00u,
	            VA_FREE_SLOTS = 0x00489800u, VA_KEEP_SLOTS = 0x004898B0u,
	            VA_PAGES = 0x0041C110u,         // the orders' and the build menu's pages again, for the unit the player has selected
	            VA_CAN_LAND = 0x0047E2D0u,      // may this unit land at this place (stdcall: unit, place)
	            VA_CAN_STAND_AT = 0x0047DB70u,  // may a unit of this type and number stand on these squares (stdcall: type, number, square, layer)
	            VA_UNFILE = 0x0047D0E0u,        // a unit out of the map's squares and its sort bucket (stdcall: unit)
	            VA_FILE = 0x0047CC30u;          // and into those of its place (stdcall: unit)
	// For how a unit moves:
	//   0x4B4F10, 0x4B4F20  the engine's allocator and its free
	//   0x43A0C0  an order node's constructor, on 0x56 bytes: (action, target, point, +0x36, +0x3A, +0x3E)
	//   0x43ACB0  puts a node first in a unit's orders: the order under it goes on when it ends
	//   0x43A1F0  an order node's end: its goal comes off the unit's course
	//   0x43AFC0  gives a unit an order; without Shift it replaces the orders it has
	//   0x43F0E0  the action the game gives a unit for a command (2: move)
	//   0x4388D0  takes an order node's goal off its unit's course, and gives it another
	typedef UnitOrdersStruct* (__thiscall *OrderMakeFn)(void* node, int action, UnitStruct* target, const int* point, int p36, int p3A, int p3E);
	typedef void (__stdcall *OrderFirstFn)(UnitStruct* unit, UnitOrdersStruct* node);
	typedef void (__thiscall *OrderEndFn)(UnitOrdersStruct* node);
	typedef void (__stdcall *OrderGiveFn)(int action, int shift, UnitStruct* unit, UnitStruct* target, const int* point, int p1, int p2);
	typedef char* (__stdcall *ActionForFn)(int* out, unsigned command, UnitStruct* unit, UnitStruct* target, const int* point);
	typedef void (__thiscall *OrderGoalFn)(UnitOrdersStruct* node, void* goal);
	const DWORD VA_ORDER_MAKE = 0x0043A0C0u, VA_ORDER_FIRST = 0x0043ACB0u,
	            VA_ORDER_END = 0x0043A1F0u, VA_ORDER_GIVE = 0x0043AFC0u, VA_ACTION_FOR = 0x0043F0E0u, VA_ORDER_GOAL = 0x004388D0u;
	const char* const kLandIfCan = reinterpret_cast<const char*>(0x005012BCu);     // "VTOL_LANDIFCAN", as STOP pushes it for an aircraft (0x401C86)
	const char* const kHelpBuild = reinterpret_cast<const char*>(0x005013F0u);     // "HelpBuild", as a guard's assist pushes it (0x406636)
	const char* const kAirHelpBuild = reinterpret_cast<const char*>(0x00501A30u);  // "VTOL_HelpBuild", an aircraft's (0x4100C2)
	const unsigned kMoveCommand = 2;
	const DWORD VT_AIR_COURSE = 0x004FD9B0u;
	const char* const kGetBuilt = reinterpret_cast<const char*>(0x005012ECu);      // "GETBUILT", as the factory pushes it (0x40299B)
	const char* const kAddBuild = reinterpret_cast<const char*>(0x005026B8u);      // the menu's two sounds (0x419B27, 0x419B2E)
	const char* const kSubBuild = reinterpret_cast<const char*>(0x005026ACu);
	const int STATE_ON = 1, STATE_BUILDING = 8;
	const int kAskEvery = 30;           // game ticks between two times a hardpoint is asked for a build that got none
	const int kTryEvery = 15;           // and for one whose piece is not free yet, as the factory's order tries (0x4028A2)

	// The calls of the engine this module answers in the engine's place, each an `E8 rel32`:
	//   0x41B9A1  in the build's finish 0x41B8D0: takes a finished unit that moves off its carrier.
	//             A unit built on a piece stays there until its builder's script releases it.
	//   0x41AC3C  the build menu's click on a unit type: 0x419B00(name, unit, +-1 or +-5).
	//   0x419A14, 0x419A39  the menu's labels: 0x439D80(unit, type), what the unit has queued of a type.
	//   0x499278  the unit under the pointer: 0x48CD80(), stored to main+0x2CBA (0x499283). A unit
	//             on a piece is found there before the unit that carries it, and cannot be
	//             selected: the click would select nothing.
	//   0x48AFB0, 0x48BA4C  the fit of a unit to its place, 0x48A870(unit), after it has moved: its
	//             height and its tilt by the ground, the sea and its type. A unit that has just changed
	//             to another of its forms comes to them over a while (Blend). Escalation and Total
	//             Mayhem have the first at 0x48AFB4: their self-repair, just before it, is 4 bytes longer.
	//   0x48CD51  the order pass, drawn while Shift is held (0x48CC30): 0x439B30(unit, mask, ctx,
	//             view, flag) draws a selected unit's orders and, with +showranges, its ranges.
	//             The ranges of the unit's extensions are drawn after it.
	//   0x45958C  the shadow of a unit that moves: 0x45A470(composite) makes the draw's scratch frame
	//             the black shape of the unit's own picture. What the unit carries is painted into the
	//             scratch after the shadow is drawn (0x459646), so it is in no shadow: for a Lua unit
	//             the finished units on it are painted in first.
	//   0x469CB9  the unit labels' health bar: 0x46A430(ctx, unit, x, y), for each of the watched
	//             player's units on the screen when the player has damage bars on. Not called for a
	//             unit whose script hid its bar.
	// The builds need the first four; each of the others is left out alone when its call is not stock.
	struct CallSite { DWORD at, to; void* ours; const char* what; DWORD orAt; };     // orAt: where some mods have it, or 0
	int __stdcall FinishDetach(UnitStruct* built, UnitStruct* carrier, int piece, int how);
	void __stdcall MenuQueue(const char* name, UnitStruct* unit, int amount);
	int __stdcall MenuCount(UnitStruct* unit, int type);
	unsigned short __stdcall UnderPointer();
	int __stdcall CanLand(UnitStruct* unit, const int* at);
	void __stdcall HeightOf(UnitStruct* unit);
	int __stdcall CanStandAt(const UnitDefStruct* def, int number, int square, int layer);
	void __stdcall OrderPass(UnitStruct* unit, int mask, OFFSCREEN* ctx, void* view, int flag);
	void __stdcall HealthBarOf(OFFSCREEN* ctx, UnitStruct* unit, int x, int y);
	void ShadowOf();
	void PadSpray();
	const DWORD VA_ORDER_PASS = 0x00439B30u, VA_RANGE_CIRCLE = 0x00438EA0u, VA_HEALTH_BAR = 0x0046A430u;
	const DWORD VA_HEIGHT = 0x0048A870u;
	const int kNeeded = 4;
	const CallSite kCallSites[] = {
		{ 0x0041B9A1u, VA_ATTACH, FinishDetach, "a unit finished on a piece is taken off it at once" },
		{ 0x0041AC3Cu, VA_QUEUE, MenuQueue, "the build menu queues nothing for a unit with hardpoints to build on" },
		{ 0x00419A14u, VA_QUEUED_COUNT, MenuCount, "the build menu does not count what a unit has queued for its hardpoints" },
		{ 0x00419A39u, VA_QUEUED_COUNT, MenuCount, "the build menu does not count what a unit has queued for its hardpoints" },
		{ 0x00499278u, 0x0048CD80u, UnderPointer, "a click on a unit built on a piece does not select the unit that carries it" },
		{ 0x0040F417u, VA_CAN_LAND, CanLand, "an aircraft that carries units does not land" },
		{ 0x0040F57Cu, VA_CAN_LAND, CanLand, "an aircraft that carries units does not land" },
		{ 0x0043D912u, VA_CAN_STAND_AT, CanStandAt, "what a unit carries can stop it, and an aircraft that carries units does not land" },
		{ 0x0048AFB0u, VA_HEIGHT, HeightOf, "a unit that changes to another of its forms is at its new height at once", 0x0048AFB4u },
		{ 0x0048BA4Cu, VA_HEIGHT, HeightOf, "another machine's unit that changes to another of its forms is at its new height at once" },
		{ 0x0048CD51u, VA_ORDER_PASS, OrderPass, "+showranges does not show the ranges of a unit's extensions" },
		{ 0x004025AEu, VA_SPRAY, PadSpray, "the spray over an aircraft on the pad of a unit in the air is drawn under that unit" },
		{ 0x0045958Cu, 0x0045A470u, ShadowOf, "what a unit carries is not in its shadow" },
		{ 0x00469CB9u, VA_HEALTH_BAR, HealthBarOf, "self:SetHealthBar hides no health bar" },
	};
	const int kCallSiteCount = (int)_countof(kCallSites);
	const int kBarSite = kCallSiteCount - 1;
	std::unique_ptr<SingleHook> s_callHooks[_countof(kCallSites)];
	BYTE s_callRel[_countof(kCallSites)][4];
	bool s_bays;                        // the finish leaves a built unit on its piece: units are built on pieces

	Unit* LuaOf(const UnitStruct* unit) { return unit && unit->UnkPTR2 ? CobInterpreter::LuaOf(unit->UnkPTR2) : NULL; }
	const UnitDefStruct* TypeAt(int type)
	{
		const TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
		return ta && ta->UnitDef && type > 0 && (unsigned)type < ta->UNITINFOCount ? &ta->UnitDef[type] : NULL;
	}
	int TypeOf(const UnitDefStruct* def)
	{
		const TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
		return def && ta && ta->UnitDef ? (int)(def - ta->UnitDef) : 0;
	}

	void Why(char* why, const char* format, ...)
	{
		va_list args;
		va_start(args, format);
		_vsnprintf_s(why, UG_WHY, _TRUNCATE, format, args);
		va_end(args);
	}

	// Whether the player can select what a unit built on a piece: an extension he cannot. Every way of
	// selecting asks for the unit's "selectable" bit and that no unit but an air pad carries it
	// (0x48C4AD..0x48C4EF), so on a host that is a pad a box took the extensions with it. Without the
	// bit the unit's own tick deselects it too (0x48AE1E..0x48AE59).
	void Selectable(UnitStruct* built, bool may)
	{
		built->UnitSelected = may ? built->UnitSelected | UnitValid2_State : built->UnitSelected & ~(unsigned)UnitValid2_State;
	}

	// What the unit of number `from` built is known as built by `to`; by no one with 0, and then the
	// player can select it: an extension that outlives its host is a unit like any other.
	void PassBuilt(int from, int to)
	{
		for (int i = 1; i < UG_UNIT_IDS; i++)
			if (s_builtBy[i] == from)
			{
				s_builtBy[i] = (uint16_t)to;
				if (UnitStruct* left = to ? NULL : UnitAt(i))
					Selectable(left, true);
			}
	}

	// What the unit carries on the piece, if anything.
	UnitStruct* OnPiece(const UnitStruct* unit, int piece)
	{
		int n = 0;
		for (UnitStruct* c = NextCarried(unit, NULL); c && n < UG_UNIT_IDS; c = NextCarried(unit, c), n++)
			if (c->CarrierPiece == piece)
				return c;
		return NULL;
	}

	// The same for a script: a unit that lives, and with `built` one of the player's that this unit built there.
	int UG OnPieceOf(void* u, int piece, int built)
	{
		const UnitStruct* unit = UnitOf(u);
		int n = 0;
		for (const UnitStruct* c = unit ? NextCarried(unit, NULL) : NULL; c && n < UG_UNIT_IDS; c = NextCarried(unit, c), n++)
			if (c->CarrierPiece == piece && (c->UnitSelected & UnitAlive_State)
				&& (!built || (c->cOwnerID == unit->cOwnerID && s_builtBy[(uint16_t)c->UnitInGameIndex] == (uint16_t)unit->UnitInGameIndex)))
				return c->UnitInGameIndex;
		return 0;
	}
	int UG Reserved(void* u, int piece)
	{
		const UnitStruct* unit = UnitOf(u);
		return unit && LuaDrones::Kept((uint16_t)unit->UnitInGameIndex, piece);
	}

	const char kTaken[] = "another unit has taken its place already", kBecoming[] = "a unit is being made in another's place just now";
	bool s_becoming;                    // a unit is being made in another's place (Become): its Create runs meanwhile

	int JobAt(const Unit* u, int id)
	{
		for (int i = 0; i < u->jobCount; i++)
			if (u->jobs[i].id == id)
				return i;
		return -1;
	}

	// The units under construction on the unit's pieces: the same on every machine, whoever builds them.
	int UG Jobs(void* u, UgJob* out, int room)
	{
		const UnitStruct* unit = UnitOf(u);
		int n = 0, walked = 0;
		for (const UnitStruct* c = unit ? NextCarried(unit, NULL) : NULL; c && walked < UG_UNIT_IDS; c = NextCarried(unit, c), walked++)
		{
			if (!(c->UnitSelected & UnitAlive_State) || !Unfinished(c))
				continue;
			if (n < room)
			{
				out[n].id = c->UnitInGameIndex;
				out[n].piece = c->CarrierPiece;
				out[n].left = c->Nanoframe;
			}
			n++;
		}
		return n;
	}
	int UG Built(int other)
	{
		const UnitStruct* unit = UnitAt(other);
		return unit && !Unfinished(unit);
	}

	// Whether no unit but that one is filed in the squares a unit of the type covers from there.
	bool SquaresFree(const UnitDefStruct* def, int cx, int cz, int number)
	{
		const TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
		for (int row = 0; row < def->FootY; row++)
			for (int col = 0; col < def->FootX; col++)
			{
				const unsigned short on = ta->FeatureMap[(cz + row) * ta->FeatureMapSizeX + cx + col].occupyingUnitNumber;
				if (on && on != number)
					return false;
			}
		return true;
	}

	// Whether no other unit stands where a unit of the type would begin on a building's piece: the
	// one built before may not have left the yard yet. The factory's own order waits for that
	// too, by a test of the ground (0x47DB70 at 0x402899) that a unit carried on a piece has no
	// need of: here the building's own squares are free to it, yard or not.
	bool PadClear(UnitStruct* unit, const UnitDefStruct* made, int piece)
	{
		const TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
		int at[3] = { 0, 0, 0 };
		reinterpret_cast<PiecePlaceFn>(VA_PIECE_PLACE)(at, unit, piece);
		const int cx = (at[0] - (made->FootX << 19) + 0x80000) >> 20, cz = (at[2] - (made->FootY << 19) + 0x80000) >> 20;
		if (!ta->FeatureMap || cx < 0 || cz < 0 || cx + made->FootX > ta->FeatureMapSizeX || cz + made->FootY > ta->FeatureMapSizeY)
			return false;
		return SquaresFree(made, cx, cz, unit->UnitInGameIndex);
	}

	// Starts a unit of the type on the piece, as the factory's order does (0x4027D9..0x4029C7) but
	// for its test of the ground under the pad, which a carried unit does not stand on. The new
	// unit's number; 0 and why.
	int StartJob(Unit* u, UnitStruct* unit, int type, int piece, bool fromMenu, char* why)
	{
		const UnitDefStruct* def = unit->UnitType;
		const UnitDefStruct* made = TypeAt(type);
		bool listed = false;
		if (!def || !made)
			return Why(why, "there is no such unit"), 0;
		// The finish 0x41B8D0 does nothing for a builder whose type has no build list (0x41B8F0).
		if (!(def->UnitTypeMask_0 & UNITINFOMASK_0::builder) || !def->CANBUILD_ptr)
			return Why(why, "the unit is no builder: its unit file has no Builder=1"), 0;
		// The menu's own buttons are what a player may build, as for a stock plant, whose order reads no list.
		for (int i = 0; i < def->canbuildCount && !listed; i++)
			listed = def->CANBUILD_ptr[i] == (short)type;
		if (!listed && !fromMenu)
			return Why(why, "%.31s is not in the unit's build list", made->UnitName), 0;
		if (!made->bmcode)
			return Why(why, "%.31s does not move: the game carries no building", made->UnitName), 0;
		if (!(unit->UnitSelected & UnitAlive_State) || Unfinished(unit))
			return Why(why, "the unit is not finished itself"), 0;
		if (unit->TransporterUnit_p)
			return Why(why, "a unit that is carried builds nothing on itself"), 0;
		if (u->leaving)
			return Why(why, kTaken), 0;
		if (s_becoming)                     // what it begins would be written over by what it takes over
			return Why(why, kBecoming), 0;
		if (piece < 0 || piece > 126 || !HasPiece(u, piece))
			return Why(why, "a unit is built on one of the model's first 127 pieces"), 0;
		if (OnPiece(unit, piece) || LuaDrones::Kept((uint16_t)unit->UnitInGameIndex, piece))
			return Why(why, "the piece is taken"), 0;
		if (u->jobCount >= UG_JOBS)
			return Why(why, "a unit builds %d units at once at most", UG_JOBS), 0;
		int at[3] = { 0, 0, 0 };
		reinterpret_cast<PiecePlaceFn>(VA_PIECE_PLACE)(at, unit, piece);
		UnitStruct* frame = UNITS_CreateUnit(unit->cOwnerID, type, at[0], at[1], at[2], false, 1, 0);
		if (!frame)
			return Why(why, "the game made no %.31s: the player has no room for another unit", made->UnitName), 0;
		reinterpret_cast<AttachFn>(VA_ATTACH)(frame, unit, piece, 1);
		if (frame->TransporterUnit_p != unit)
		{
			reinterpret_cast<DamageFn>(VA_DAMAGE)(unit, frame, 30000, 9, 0);
			return Why(why, "the game did not put the %.31s on the piece", made->UnitName), 0;
		}
		frame->UnitSelected = (frame->UnitSelected & ~(unsigned)UnitStanding_State) | (unit->UnitSelected & UnitStanding_State);    // as a plant's unit gets them (0x40294D..0x40298C)
		int getBuilt = 0;
		reinterpret_cast<ActionNamedFn>(VA_ACTION_NAMED)(&getBuilt, kGetBuilt);
		if (getBuilt)
			reinterpret_cast<AppendOrderFn>(VA_APPEND_ORDER)(getBuilt, 1, frame, unit, NULL, 0, 0);
		Unit::Job& j = u->jobs[u->jobCount++];
		j.id = (uint16_t)frame->UnitInGameIndex;
		j.speed = 1.0f;
		j.paused = false;
		s_builtBy[j.id] = (uint16_t)unit->UnitInGameIndex;
		u->built = true;
		if (UgHostHolds(u->host, piece) == UG_HOLDS_DRONE)
			LuaDrones::Begun(unit, frame);
		unsigned char said[UG_BEGUN];
		Send(u, said, UgHostBegun(u->host, j.id, said));
		return j.id;
	}

	// As the factory's order ends a build it is told to drop (0x402653..0x402701): the metal the
	// frame took comes back to the builder, and the frame is gone.
	void CancelJob(Unit* u, UnitStruct* unit, int i)
	{
		UnitStruct* frame = UnitAt(u->jobs[i].id);
		u->jobs[i] = u->jobs[--u->jobCount];
		if (!frame || frame->TransporterUnit_p != unit || !Unfinished(frame) || !frame->UnitType)
			return;
		unit->MetalRefund += (float)(int)((1.0f - frame->Nanoframe) * frame->UnitType->buildcostmetal);
		reinterpret_cast<DamageFn>(VA_DAMAGE)(unit, frame, 30000, 9, 0);
	}

	// A unit the unit built and still carries leaves the game: a frame as a cancelled build, with
	// the metal of the work lost given back; a finished one by the same damage and its kind (30000 of
	// kind 9, the factory's for a frame it gives up, 0x4026F6..), which takes it away with no wreck.
	int UG RemoveBuilt(void* u, int other, char* why)
	{
		UnitStruct* unit = UnitOf(u);
		UnitStruct* built = UnitAt(other);
		if (!unit || !built || built->TransporterUnit_p != unit || s_builtBy[(uint16_t)built->UnitInGameIndex] != unit->UnitInGameIndex)
			return Why(why, "this unit did not build it, or does not carry it"), 0;
		const int i = JobAt(Of(u), other);
		if (i >= 0)
		{
			CancelJob(Of(u), unit, i);
			return 1;
		}
		for (int n = 0; n < 8 && built->TransporterUnit_p == unit && !(built->UnitSelected & UnitDying_State); n++)
			reinterpret_cast<DamageFn>(VA_DAMAGE)(unit, built, 30000, 9, 0);
		return 1;
	}

	// ---- how a unit moves ----

	// A task a drone's own script gives it, handled as its mothership's: true, and what came of it.
	bool DroneItself(UnitStruct* unit, const UgTask& t, int* done, char* why)
	{
		const int mother = LuaDrones::MotherOf((uint16_t)unit->UnitInGameIndex);
		UnitStruct* with = mother ? UnitAt(mother) : NULL;
		const Unit* of = with ? LuaOf(with) : NULL;
		if (!of)
			return false;
		*done = LuaDrones::Task(with, of->host, unit->UnitInGameIndex, t, why);
		return true;
	}
	// The engine's action for the unit's own task, 0 for none, and where it is.
	int Ask(Unit* u, UnitStruct* unit, int point[3] = NULL, UnitStruct** about = NULL, int i = 0)
	{
		const UgTask& t = u->task;
		UnitStruct* target = t.what == UG_TASK_ATTACK || t.what == UG_TASK_GUARD ? UnitAt(t.target) : NULL;
		int at[3] = { 0, 0, 0 }, action = 0;
		if (target)
			PlaceOf(target, at);
		else if (t.what == UG_TASK_ATTACK || t.what == UG_TASK_GUARD)
			return 0;
		else
		{
			at[0] = (int)(t.points[i][0] * 65536.0);
			at[2] = (int)(t.points[i][1] * 65536.0);
			at[1] = std::max((int)GetPosHeight(reinterpret_cast<Position_Dword*>(at)), 0) << 16;
		}
		const char* found = reinterpret_cast<ActionForFn>(VA_ACTION_FOR)(&action, t.what == UG_TASK_PATROL ? 9 : t.what == UG_TASK_GUARD ? 7 : 3, unit, target, at);
		if (point)
			memcpy(point, at, sizeof at);
		if (about)
			*about = target;
		return found ? (unsigned char)*found : 0;
	}

	int LayerOfUnit(const UnitStruct* unit)
	{
		if (!unit)
			return UG_LAYER_GROUND;
		if (unit->TransporterUnit_p)
			return UG_LAYER_CARRIED;
		return (unit->UnitSelected & UnitLayer_Mask) == UnitLayer_Air ? UG_LAYER_AIR : UG_LAYER_GROUND;
	}
	int UG Layer(void* u) { return LayerOfUnit(UnitOf(u)); }
	int UG LayerOfOther(int other) { return LayerOfUnit(UnitAt(other)); }
	int UG MotherOf(int other) { return LuaDrones::MotherOf(other); }

	bool s_moves;                       // the mover's code is the stock one: the limits and Steer work
	BYTE s_lua[UG_UNIT_IDS];            // a unit's number -> a Lua unit has it: the mover's hooks look no further for any other

	bool HookMover();                   // below, with the other hooks: the mover's are in, or s_moves is false

	bool Flies(const UnitDefStruct* def) { return (def->UnitTypeMask_0 & UNITINFOMASK_0::canfly) != 0; }

	int UG Limit(void* u, int what, double value, char* why)
	{
		Unit* self = Of(u);
		const UnitStruct* unit = UnitOf(u);
		const UnitDefStruct* def = unit ? unit->UnitType : NULL;
		if (!def)
			return Why(why, "the unit is gone"), 0;
		if (!(def->UnitTypeMask_0 & UNITINFOMASK_0::canmove))       // by its type: a unit has no mover yet when its script is made
			return Why(why, "%.31s does not move", def->UnitName), 0;
		if (what == UG_LIMIT_ALTITUDE && !Flies(def))
			return Why(why, "%.31s is no aircraft", def->UnitName), 0;
		if (value >= 0 ? !HookMover() : !s_moves)
			return Why(why, "the game's code for how units move is not the stock one: no limit is set"), 0;
		if (what == UG_LIMIT_ALTITUDE)
			self->altitude = value < 0 ? -1 : (int)(value < (short)def->cruisealt ? value : (short)def->cruisealt);
		else
			(what == UG_LIMIT_SPEED ? self->speedLimit : self->turnLimit) = value < 0 ? -1.0f : (float)(value > 1 ? 1 : value);
		return 1;
	}

	bool OnMap(double x, double z)          // map pixels
	{
		const TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
		return x >= 0 && z >= 0 && x < ta->FeatureMapSizeX * 16.0 && z < ta->FeatureMapSizeY * 16.0;
	}

	const int MOVE_TASK = UG_MOVE_TAKEOFF + 1;      // beside UG_MOVE_*: the unit's own task

	// What the script asked of the unit's orders is done at the end of the unit's tick, outside the
	// engine's order handlers: one of them may be what started the script's call.
	int UG Moves(void* u, int what, const double* xz, char* why)
	{
		Unit* self = Of(u);
		UnitStruct* unit = UnitOf(u);
		const UnitDefStruct* def = unit ? unit->UnitType : NULL;
		if (!def)
			return Why(why, "the unit is gone"), 0;
		if (!(def->UnitTypeMask_0 & UNITINFOMASK_0::canmove))       // by its type: a unit has no mover yet when its script is made
			return Why(why, "%.31s does not move", def->UnitName), 0;
		if (Unfinished(unit))
			return Why(why, "the unit is not finished itself"), 0;
		if (what == UG_MOVE_GOTO || what == UG_MOVE_HALT)
		{	// a drone's own script and its mothership's give it the same tasks
			UgTask t = {};
			t.what = what == UG_MOVE_GOTO ? UG_TASK_GOTO : UG_TASK_HALT;
			t.piece = -1;
			t.count = what == UG_MOVE_GOTO;
			for (int i = 0; i < 2 && t.count; i++)
				t.points[0][i] = xz[i];
			int done = 0;
			if (DroneItself(unit, t, &done, why))
				return done;
		}
		if (unit->TransporterUnit_p)
			return Why(why, "a unit that is carried goes nowhere by itself"), 0;
		const bool air = (unit->UnitSelected & UnitLayer_Mask) == UnitLayer_Air;
		switch (what)
		{
		case UG_MOVE_GOTO:
			if (!OnMap(xz[0], xz[1]))
				return Why(why, "the point is not on the map"), 0;
			self->goTo[0] = (int)(xz[0] * 65536.0);
			self->goTo[1] = *reinterpret_cast<const int*>(&unit->ZPos__);
			self->goTo[2] = (int)(xz[1] * 65536.0);
			break;
		case UG_MOVE_HALT:
			break;
		case UG_MOVE_LAND:
			if (!Flies(def))
				return Why(why, "%.31s is no aircraft", def->UnitName), 0;
			if (!air)
				return Why(why, "the unit has landed"), 0;
			break;
		case UG_MOVE_TAKEOFF:
			if (!Flies(def))
				return Why(why, "%.31s is no aircraft", def->UnitName), 0;
			if (air)
				return Why(why, "the unit is in the air"), 0;
			break;
		default:
			return Why(why, "the game moves no unit so"), 0;
		}
		self->moving = what + 1;
		return 1;
	}

	// self:Attack, self:Guard and self:Patrol; and what a mothership tells a drone of hers.
	int UG Task(void* u, int drone, const UgTask* t, char* why)
	{
		Unit* self = Of(u);
		UnitStruct* unit = UnitOf(u);
		const UnitDefStruct* def = unit ? unit->UnitType : NULL;
		int done = 0;
		if (!def)
			return Why(why, "the unit is gone"), 0;
		if (t->what == UG_TASK_DOCK && !HasPiece(u, t->piece))
			return Why(why, "the model has no such piece"), 0;
		if (drone)
			return LuaDrones::Task(unit, self->host, drone, *t, why);
		if (Unfinished(unit))
			return Why(why, "the unit is not finished itself"), 0;
		if (DroneItself(unit, *t, &done, why))
			return done;
		if (unit->TransporterUnit_p)
			return Why(why, "a unit that is carried goes nowhere by itself"), 0;
		if (!(def->UnitTypeMask_0 & UNITINFOMASK_0::canmove) && t->what != UG_TASK_ATTACK && t->what != UG_TASK_STRIKE)
			return Why(why, "%.31s does not move", def->UnitName), 0;
		for (int i = 0; i < t->count; i++)
			if (!OnMap(t->points[i][0], t->points[i][1]))
				return Why(why, "the point is not on the map"), 0;
		if (t->what == UG_TASK_ATTACK || t->what == UG_TASK_GUARD)
		{
			UnitStruct* target = UnitAt(t->target);
			PlayerStruct* owner = OwnerOf(unit);
			if (!target || !owner || !CheckUnitInPlayerLOS(owner, target))
				return Why(why, "the unit is gone, or out of sight"), 0;
			if (target == unit)
				return Why(why, "a unit neither attacks nor guards itself"), 0;
			const bool enemy = target->cOwnerID != unit->cOwnerID && target->cOwnerID < 10
				&& !owner->AllyFlagAry[(BYTE)(*TAmainStruct_PtrPtr)->Players[target->cOwnerID].PlayerAryIndex];
			if (enemy != (t->what == UG_TASK_ATTACK))
				return Why(why, enemy ? "it is an enemy" : "it is no enemy"), 0;
		}
		self->task = *t;
		if (!Ask(self, unit))
			return Why(why, "the game has no such order for %.31s", def->UnitName), 0;
		self->moving = MOVE_TASK + 1;
		return 1;
	}

	// The order the script's GoTo or TakeOff put first, where it is in the unit's list: the place
	// that points at it. NULL once the engine has ended it.
	UnitOrdersStruct** Went(Unit* u, UnitStruct* unit)
	{
		UnitOrdersStruct** link = &unit->UnitOrders;
		for (int n = 0; u->went && *link && n < 64; n++, link = &(*link)->NextOrder)
			if (*link == u->went)
				return (*link)->StartTime == u->wentAt ? link : NULL;
		return NULL;
	}

	// The same by its place in the list, from 1, as a saved game keeps it: the engine makes the unit's
	// orders again in their order (0x48755A..0x4875C2). 0: none.
	int PlaceOfWent(Unit* u, UnitStruct* unit)
	{
		UnitOrdersStruct** link = Went(u, unit);
		int place = link ? 1 : 0;
		for (const UnitOrdersStruct* node = unit->UnitOrders; link && node != *link; node = node->NextOrder)
			place++;
		return place;
	}

	void WentAtPlace(Unit* u, const UnitStruct* unit, int place)
	{
		UnitOrdersStruct* node = place > 0 && place <= 64 ? unit->UnitOrders : NULL;
		for (int n = 1; node && n < place; n++)
			node = node->NextOrder;
		u->went = node;
		u->wentAt = node ? node->StartTime : 0;
	}

	// Takes that order out of the unit's orders, as the engine takes a unit's orders away for a new
	// one (0x43AE31..0x43AE52): the order under it goes on.
	void EndWent(Unit* u, UnitStruct* unit)
	{
		if (UnitOrdersStruct** link = Went(u, unit))
		{
			UnitOrdersStruct* node = *link;
			if (node != unit->UnitOrders)
				node->Order_State |= 0x10000;
			*link = node->NextOrder;
			reinterpret_cast<OrderEndFn>(VA_ORDER_END)(node);
			free_SafeWay(node);
		}
		u->went = NULL;
	}

	// An order of that action, put first in the unit's list: the order, or null.
	UnitOrdersStruct* PutFirst(UnitStruct* unit, int action, UnitStruct* target, const int* point)
	{
		void* block = action ? malloc_SafeWay(sizeof(UnitOrdersStruct)) : NULL;
		if (!block)
			return NULL;
		UnitOrdersStruct* node = reinterpret_cast<OrderMakeFn>(VA_ORDER_MAKE)(block, action, target, point, 0, 0, 0);
		reinterpret_cast<OrderFirstFn>(VA_ORDER_FIRST)(unit, node);
		return node;
	}

	// A move order to the point, put first: the unit goes there, then goes on with the orders it has.
	void GoFirst(Unit* u, UnitStruct* unit, const int point[3])
	{
		int action = 0;
		const char* found = reinterpret_cast<ActionForFn>(VA_ACTION_FOR)(&action, kMoveCommand, unit, NULL, point);
		if (UnitOrdersStruct* node = PutFirst(unit, found ? (unsigned char)*found : 0, NULL, point))
		{
			u->went = node;
			u->wentAt = node->StartTime;
		}
	}

	// ---- an air base calls its player's damaged aircraft in (script:CanCallIn) ----
	// The engine sends an aircraft to a pad from its attack, guard and patrol orders only, when it
	// has under 3/4 of its health (0x410F48..0x410F5D): it looks for a pad (0x40B530, within 0xF00)
	// and puts VTOL_Landing on it first in its orders (0x410FE7..0x41101A). An aircraft with nothing
	// to do is left where it is: VTOL_Standby 0x40F7D0 does not look. That is all a COB script's
	// pad gets, and a Lua script's without CanCallIn. One with it is asked once a second about
	// those aircraft of its player, the nearest first, while it has a pad free for one more; the
	// one it says yes to gets the same order first in its orders, over a move back to where it was:
	// it leaves the pad when the landing ends, as one on patrol does.
	const char* const kLanding = reinterpret_cast<const char*>(0x00501B94u);       // "VTOL_LANDING", as the patrol names it (0x411003)
	void* const kStandbyOrder = reinterpret_cast<void*>(0x0040F7D0u);              // VTOL_Standby
	void* const kLandingOrder = reinterpret_cast<void*>(0x004118E0u);              // VTOL_Landing
	const int kCallEvery = 30, kCallReach = 0xF00, kCallAsked = 16;

	void* OrderCode(const UnitOrdersStruct* order)
	{
		const COBHandle* begin = COBSciptHandler_Begin ? *COBSciptHandler_Begin : NULL;
		const COBHandle* end = COBSciptHandler_End ? *COBSciptHandler_End : NULL;
		return order && begin && end > begin && order->COBHandler_index < end - begin ? begin[order->COBHandler_index].orderFunctionPointer : NULL;
	}

	void CallIn(Unit* u, UnitStruct* unit)
	{
		const TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
		const UnitDefStruct* def = unit->UnitType;
		if (!(UgHostAsks(u->host) & UG_ASKS_CALLIN) || !ta || !def || !(def->UnitTypeMask_0 & isairbase) || unit->cOwnerID >= 10
			|| Unfinished(unit) || (ta->GameTime + unit->UnitInGameIndex) % kCallEvery)
			return;
		int first, last;
		StretchOf(ta->Players[unit->cOwnerID], &first, &last);
		int here[3], coming = 0, found = 0;
		struct { int id; double far_; } nearest[kCallAsked];
		PlaceOf(unit, here);
		for (int id = first; id <= last; id++)
		{
			const UnitStruct* a = UnitAt(id);
			const UnitDefStruct* type = a ? a->UnitType : NULL;
			if (!type || a == unit || a->cOwnerID != unit->cOwnerID || !(type->UnitTypeMask_0 & canfly) || (a->UnitSelected & UnitDying_State))
				continue;
			const void* code = OrderCode(a->UnitOrders);
			if (code == kLandingOrder && a->UnitOrders->AttackTargat == unit)
				coming++;
			if (code != kStandbyOrder || a->TransporterUnit_p || Unfinished(a) || LuaDrones::MotherOf(id) || (type->UnitTypeMask_0 & isairbase)
				|| a->Health >= (int)((*reinterpret_cast<const uint32_t*>(&type->nMaxHP) >> 2) * 3))
				continue;
			int there[3];
			PlaceOf(a, there);
			const double dx = ((double)here[0] - there[0]) / 65536.0, dz = ((double)here[2] - there[2]) / 65536.0, far_ = dx * dx + dz * dz;
			if (far_ > (double)kCallReach * kCallReach || (found == kCallAsked && far_ >= nearest[kCallAsked - 1].far_))
				continue;
			int at = found < kCallAsked ? found++ : kCallAsked - 1;
			for (; at > 0 && nearest[at - 1].far_ > far_; at--)
				nearest[at] = nearest[at - 1];
			nearest[at].id = id;
			nearest[at].far_ = far_;
		}
		if (!found)
			return;
		int32_t pads[4] = { -1, -1, -1, -1 };
		if (!LuaUnits::Query(u, "QueryLandingPad", pads))
			return;
		int room = -coming;
		for (int i = 0; i < 4; i++)
		{
			bool taken = pads[i] < 0;
			for (int j = 0; j < i && !taken; j++)
				taken = pads[j] == pads[i];
			room += !taken && !OnPiece(unit, pads[i]);
		}
		int landing = 0;
		reinterpret_cast<ActionNamedFn>(VA_ACTION_NAMED)(&landing, kLanding);
		for (int i = 0; i < found && room > 0; i++)
		{
			if (!UgHostCallIn(u->host, nearest[i].id))
				continue;
			// the script has run: both units are looked up again
			UnitStruct* a = UnitAt(nearest[i].id);
			if (!(unit = UnitOf(u)))
				return;
			if (!a || OrderCode(a->UnitOrders) != kStandbyOrder || a->TransporterUnit_p)
				continue;
			int home[3], move = 0;
			PlaceOf(a, home);
			const char* named = reinterpret_cast<ActionForFn>(VA_ACTION_FOR)(&move, kMoveCommand, a, NULL, home);
			if (named && PutFirst(a, (unsigned char)*named, NULL, home) && PutFirst(a, landing & 0xFF, unit, NULL))
				room--;
		}
	}

	void Perform(Unit* u, UnitStruct* unit)
	{
		const int what = u->moving - 1;
		const bool alive = (unit->UnitSelected & UnitAlive_State) && !(unit->UnitSelected & UnitDying_State);
		if (alive && !unit->Mover)          // a unit just made has no mover yet: what its script asked at once waits for it
			return;
		u->moving = 0;
		if (!alive || unit->TransporterUnit_p || Unfinished(unit))
			return;
		const int* here = reinterpret_cast<const int*>(&unit->XPos__);
		if (u->patrols)
		{	// its orders are the script's own patrol: whatever comes now ends it
			u->patrols = false;
			int action = 0;
			const char* found = reinterpret_cast<ActionForFn>(VA_ACTION_FOR)(&action, kMoveCommand, unit, NULL, here);
			if (what != UG_MOVE_LAND && found && *found)
				reinterpret_cast<OrderGiveFn>(VA_ORDER_GIVE)((unsigned char)*found, 0, unit, NULL, here, 0, 0);
		}
		switch (what)
		{
		case MOVE_TASK:
		{	// an attack or a guard goes first, and the player's orders wait behind it; a patrol has no end, and takes their place
			int at[3];
			UnitStruct* about = NULL;
			EndWent(u, unit);
			if (u->task.what != UG_TASK_PATROL)
			{
				const int action = Ask(u, unit, at, &about);
				if (UnitOrdersStruct* node = PutFirst(unit, action, about, at))
				{
					u->went = node;
					u->wentAt = node->StartTime;
				}
				break;
			}
			const int from[3] = { here[0], here[1], here[2] };
			for (int i = 0; i < u->task.count; i++)
				if (const int action = Ask(u, unit, at, &about, i))
				{
					reinterpret_cast<OrderGiveFn>(VA_ORDER_GIVE)(action, u->patrols, unit, NULL, at, 0, 0);
					u->patrols = true;
					if (u->task.count == 1)     // between it and where the unit is now, as the player's own
						reinterpret_cast<OrderGiveFn>(VA_ORDER_GIVE)(action, 1, unit, NULL, from, 0, 0);
				}
			break;
		}
		case UG_MOVE_HALT:
			EndWent(u, unit);
			break;
		case UG_MOVE_GOTO:
			EndWent(u, unit);
			GoFirst(u, unit, u->goTo);
			break;
		case UG_MOVE_TAKEOFF:               // a move to where it stands lifts a landed aircraft off (0x40FB0C..0x40FBB2)
			EndWent(u, unit);
			GoFirst(u, unit, here);
			break;
		case UG_MOVE_LAND:
		{   // the order STOP gives an aircraft (0x401C67..0x401C99): it lands as the last of the orders, so it is the only one
			int action = 0;
			reinterpret_cast<ActionNamedFn>(VA_ACTION_NAMED)(&action, kLandIfCan);
			u->went = NULL;
			if (action & 0xFF)
				reinterpret_cast<OrderGiveFn>(VA_ORDER_GIVE)(action & 0xFF, 0, unit, NULL, here, 0, 0);
			break;
		}
		}
	}

	// ---- the mover's code, where a Lua unit's limits and its script's steering come in ----
	// All of it runs for the units this machine moves; another machine's are moved by what it sends.

	Unit* Moved(const UnitStruct* unit)
	{
		return unit && s_lua[(uint16_t)unit->UnitInGameIndex] ? LuaOf(unit) : NULL;
	}
	int Part(int value, float part) { return (int)((double)value * part); }
	double Eased(const Unit* u, double from, double to);

	const DWORD VA_GROUND_CAP = 0x0043CCD3u, VA_GROUND_CAPPED = 0x0043CCD8u, VA_GROUND_KEPT = 0x0043CCDBu,
	            VA_GROUND_TURN = 0x0043CFCDu, VA_TURN_TIME = 0x0043D014u,
	            VA_AIR_SPEED = 0x0043D2FBu, VA_AIR_TURN = 0x0043D542u,
	            VA_MOVE_PASS = 0x0043DD2Bu, VA_STEER_HEADING = 0x0043CF12u, VA_STEER_SPEED = 0x0043D0BAu;
	const BYTE kGroundCap[] = { 0x39, 0x45, 0x20, 0x7E, 0x03 };                         // cmp [ebp+0x20],eax; jle +3
	const BYTE kGroundTurn[] = { 0x8B, 0x44, 0x24, 0x10, 0x66, 0x8B, 0x48, 0x24 };       // mov eax,[esp+0x10]; mov cx,[eax+0x24]
	const BYTE kTurnTime[] = { 0x66, 0x8B, 0x83, 0xBA, 0x01, 0x00, 0x00 };               // mov ax,[ebx+0x1BA]
	const BYTE kAirSpeed[] = { 0x8B, 0x88, 0x9E, 0x01, 0x00, 0x00, 0x8B, 0x80, 0x92, 0x01, 0x00, 0x00 };   // mov ecx,[eax+0x19E]; mov eax,[eax+0x192]
	const BYTE kAirTurn[] = { 0x66, 0x8B, 0x90, 0xBA, 0x01, 0x00, 0x00 };                // mov dx,[eax+0x1BA]
	const BYTE kMovePass[] = { 0x8B, 0x7C, 0x24, 0x0C, 0x57 };                           // mov edi,[esp+0xC]; push edi
	const BYTE kSteerHeading[] = { 0x66, 0x2B, 0x47, 0x66, 0x8B, 0x4C, 0x24, 0x50 };     // sub ax,[edi+0x66]; mov ecx,[esp+0x50]
	const BYTE kSteerSpeed[] = { 0x8B, 0x4C, 0x24, 0x10, 0x50 };                         // mov ecx,[esp+0x10]; push eax
	struct MoveSite { DWORD at; const BYTE* bytes; size_t size; InlineX86HookRouter router; };
	std::unique_ptr<InlineSingleHook> s_moveHooks[8];      // one for each of kMoveSites

	// The speed a unit on the ground or the water may have now, in eax (0x43CCD3: the unit file's
	// top speed, by the slope, halved under water): esi the unit, ebp its mover. The five bytes
	// there end in a short jump, which a copy elsewhere would take to the wrong place: the
	// comparison is made here for every unit, and the engine goes on at one of its two ends.
	int __stdcall GroundCapRouter(PInlineX86StackBuffer regs)
	{
		const Unit* u = Moved(reinterpret_cast<UnitStruct*>(regs->Esi));
		int cap = u && u->speedLimit >= 0 ? Part((int)regs->Eax, u->speedLimit) : (int)regs->Eax;
		if (u && u->blendTicks && u->blendSpeed > cap)      // it changed to a slower form
			cap = (int)Eased(u, u->blendSpeed, cap);
		regs->Eax = (DWORD)cap;
		regs->rtnAddr_Pvoid = reinterpret_cast<LPVOID>((int)reinterpret_cast<UnitMoverStruct*>(regs->Ebp)->Speed <= cap ? VA_GROUND_KEPT : VA_GROUND_CAPPED);
		return X86STRACKBUFFERCHANGE;
	}

	// The most a unit may turn in a tick by its script's limit; -1: it has none.
	int TurnLimit(const UnitStruct* unit)
	{
		const Unit* u = Moved(unit);
		return u && u->turnLimit >= 0 && unit->UnitType ? Part(unit->UnitType->turnrate, u->turnLimit) : -1;
	}

	// The turn of this tick, clamped to the unit file's turn rate and about to be read back and
	// added to the heading (0x43CFCD): edi the unit, the mover at [esp+0x10].
	int __stdcall GroundTurnRouter(PInlineX86StackBuffer regs)
	{
		const int most = TurnLimit(reinterpret_cast<UnitStruct*>(regs->Edi));
		if (most < 0)
			return 0;
		UnitMoverStruct* mover = *reinterpret_cast<UnitMoverStruct**>(regs->Esp + 0x10);
		if (mover->TurnStep > most)
			mover->TurnStep = (short)most;
		else if (mover->TurnStep < -most)
			mover->TurnStep = (short)-most;
		return 0;
	}

	// The turn rate by which the ground step tells how far the unit runs while it turns, to brake
	// in time (0x43D014, a divisor): edi the unit, ebx its type.
	int __stdcall TurnTimeRouter(PInlineX86StackBuffer regs)
	{
		const int rate = TurnLimit(reinterpret_cast<UnitStruct*>(regs->Edi));
		if (rate < 0)
			return 0;
		regs->Eax = (regs->Eax & 0xFFFF0000u) | (DWORD)(rate > 0 ? rate : 1);
		return X86STRACKBUFFERCHANGE;
	}

	// An aircraft's acceleration and top speed, as the air step reads them (0x43D2FB): the unit at
	// [esp+0x5C]. The step never tests the speed against the top speed: it damps the velocity by
	// 1 - acceleration / top speed each tick, so that the two in the same proportion end at the
	// lower speed with the unit file's damping.
	int __stdcall AirSpeedRouter(PInlineX86StackBuffer regs)
	{
		const UnitStruct* unit = *reinterpret_cast<UnitStruct**>(regs->Esp + 0x5C);
		const Unit* u = Moved(unit);
		const UnitDefStruct* def = unit ? unit->UnitType : NULL;
		if (!u || u->speedLimit < 0 || !def || (int)def->cceleration <= 0 || (int)def->lRawSpeed_maxvelocity <= 0)
			return 0;
		int quick = Part((int)def->cceleration, u->speedLimit);
		if (quick < 1)
			quick = 1;
		const long long top = (long long)quick * (int)def->lRawSpeed_maxvelocity / (int)def->cceleration;
		regs->Ecx = (DWORD)quick;
		regs->Eax = (DWORD)(top < 1 ? 1 : top);
		return X86STRACKBUFFERCHANGE;
	}

	// An aircraft's turn rate, as the air step clamps its turn (0x43D542): ebx the unit.
	int __stdcall AirTurnRouter(PInlineX86StackBuffer regs)
	{
		const int rate = TurnLimit(reinterpret_cast<UnitStruct*>(regs->Ebx));
		if (rate < 0)
			return 0;
		regs->Edx = (regs->Edx & 0xFFFF0000u) | (DWORD)rate;
		return X86STRACKBUFFERCHANGE;
	}

	// The movement pass, between the course's step and the unit's (0x43DD2B): esi the mover, the
	// unit at [esp+0xC]. An aircraft's course has just written the height it steers to: where that
	// is the unit file's cruise altitude over the ground or the sea, the script's altitude takes
	// its place; a height an order gave (a take-off, a landing) is left alone.
	int __stdcall MovePassRouter(PInlineX86StackBuffer regs)
	{
		const UnitStruct* unit = *reinterpret_cast<UnitStruct**>(regs->Esp + 0xC);
		const Unit* u = Moved(unit);
		const UnitDefStruct* def = unit ? unit->UnitType : NULL;
		int height = 0;
		const bool docks = unit && LuaDrones::Height(unit, &height);
		if ((!docks && (!u || u->altitude < 0)) || !def || !Flies(def))
			return 0;
		AirCourseStruct* course = static_cast<AirCourseStruct*>(reinterpret_cast<UnitMoverStruct*>(regs->Esi)->MoveCourse);
		if (!course || reinterpret_cast<DWORD>(course->vtable) != VT_AIR_COURSE)
			return 0;
		if (docks)
		{	// a drone comes to the height of its piece as it nears it
			course->TargetHeight = height;
			return 0;
		}
		const int cruise = (short)def->cruisealt;
		const int bases[2] = { unit->pSortBucket ? unit->pSortBucket->unk_01 : -1, (*TAmainStruct_PtrPtr)->SeaLevel };
		for (int i = 0; i < 2; i++)
			if (bases[i] >= 0 && course->TargetHeight == (cruise + bases[i]) << 16)
			{
				course->TargetHeight = ((u->altitude < cruise ? u->altitude : cruise) + bases[i]) << 16;
				break;
			}
		return 0;
	}

	// The script's steering. The ground step has the heading to its aim on the path in ax
	// (0x43CF12, after 0x48A980) and then chooses a step of speed (0x43D0BA, eax: the unit file's
	// acceleration, or its brake rate taken off): the script is asked at the first, and the speed
	// it answered is held for the second. edi the unit; the path's next point at [esp+0x3C] and
	// [esp+0x44], the one after it at [esp+0x48] and [esp+0x50], 65536 a map pixel.
	struct { const UnitStruct* unit; int speed; } s_steered;

	int __stdcall SteerHeadingRouter(PInlineX86StackBuffer regs)
	{
		const UnitStruct* unit = reinterpret_cast<UnitStruct*>(regs->Edi);
		Unit* u = Moved(unit);
		s_steered.unit = NULL;
		if (!u || !unit->Mover || !(UgHostAsks(u->host) & UG_ASKS_STEER))
			return 0;
		const int* stack = reinterpret_cast<const int*>(regs->Esp);
		const int nextX = stack[0x3C / 4], nextZ = stack[0x44 / 4], thenX = stack[0x48 / 4], thenZ = stack[0x50 / 4];
		UgGoal goal;
		goal.x = nextX / 65536.0;
		goal.z = nextZ / 65536.0;
		goal.last = nextX == thenX && nextZ == thenZ;
		goal.heading = (short)((WORD)regs->Eax - 0x8000) * 360.0 / 65536.0;      // as Place gives a unit's heading
		goal.speed = unit->Mover->Speed / 65536.0 * 30;
		double heading = 0, speed = 0;
		const int has = UgHostSteer(u->host, &goal, &heading, &speed);
		if (has & UG_STEERS_HEADING)
			regs->Eax = (regs->Eax & 0xFFFF0000u) | (WORD)((int)floor(heading * 65536.0 / 360.0 + 0.5) + 0x8000);
		if (has & UG_STEERS_SPEED)
		{
			s_steered.unit = unit;
			s_steered.speed = speed > 30000 ? 0x7FFFFFFF / 4 : (int)(speed / 30 * 65536.0);
		}
		return 0;
	}

	int __stdcall SteerSpeedRouter(PInlineX86StackBuffer regs)
	{
		const UnitStruct* unit = reinterpret_cast<UnitStruct*>(regs->Edi);
		if (s_steered.unit != unit || !unit || !unit->Mover || !unit->UnitType)
			return 0;
		s_steered.unit = NULL;
		const int quick = (int)unit->UnitType->cceleration, brake = (int)unit->UnitType->data_16;
		int step = s_steered.speed - (int)unit->Mover->Speed;
		if (step > quick)
			step = quick;
		else if (step < -brake)
			step = -brake;
		regs->Eax = (DWORD)step;
		return 0;
	}

	const MoveSite kMoveSites[] = {
		{ VA_GROUND_CAP, kGroundCap, sizeof kGroundCap, GroundCapRouter },
		{ VA_GROUND_TURN, kGroundTurn, sizeof kGroundTurn, GroundTurnRouter },
		{ VA_TURN_TIME, kTurnTime, sizeof kTurnTime, TurnTimeRouter },
		{ VA_AIR_SPEED, kAirSpeed, sizeof kAirSpeed, AirSpeedRouter },
		{ VA_AIR_TURN, kAirTurn, sizeof kAirTurn, AirTurnRouter },
		{ VA_MOVE_PASS, kMovePass, sizeof kMovePass, MovePassRouter },
		{ VA_STEER_HEADING, kSteerHeading, sizeof kSteerHeading, SteerHeadingRouter },
		{ VA_STEER_SPEED, kSteerSpeed, sizeof kSteerSpeed, SteerSpeedRouter },
	};

	// ---- what a unit carries, and the map's squares ----
	// A carried unit that has a mover is filed in the squares beneath it at every tick, as a unit
	// of its own layer (0x43D6D0..0x43D775, 0x47CC30), where another holds none. The tests of a
	// place take a square another unit is filed in as taken: the landing test (0x47E2D0, for the
	// place an aircraft is over at 0x40F417 and for the places it tries around it at 0x40F57C;
	// 0x47E4CA..0x47E4F3) and the movement step's test of the place it moves a unit to (0x47DB70
	// at 0x43D912, without which a ground unit stands and an aircraft stays of the air,
	// 0x43D92F..0x43DA0B). So an aircraft with a unit aboard never lands, and a unit whose pieces
	// reach past its own squares is stopped by what stands on them. What a Lua unit itself carries
	// is taken out of the squares it would stand on before each test; its next tick files it again.
	void Unfile(const UnitStruct* unit, int left, int top)
	{
		const TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
		if (!ta->FeatureMap)
			return;
		for (int z = top < 0 ? 0 : top; z < top + unit->SizeFootZ && z < ta->FeatureMapSizeY; z++)
			for (int x = left < 0 ? 0 : left; x < left + unit->SizeFootX && x < ta->FeatureMapSizeX; x++)
			{
				FeatureStruct* square = &ta->FeatureMap[z * ta->FeatureMapSizeX + x];
				const UnitStruct* on = UnitAt(square->occupyingUnitNumber);
				if (on && on->TransporterUnit_p == unit)
					square->occupyingUnitNumber = 0;
				on = UnitAt(square->airborneUnitNumber);
				if (on && on->TransporterUnit_p == unit)
					square->airborneUnitNumber = 0;
			}
	}
	bool Carries(const UnitStruct* unit)
	{
		return unit && unit->FirstTransportedUnit_p && s_lua[(uint16_t)unit->UnitInGameIndex];
	}

	int __stdcall CanLand(UnitStruct* unit, const int* at)
	{
		if (at && Carries(unit))                // the test's own squares, 0x47E2F4..0x47E31A
			Unfile(unit, (at[0] - (unit->SizeFootX << 19) + 0x80000) >> 20, (at[2] - (unit->SizeFootZ << 19) + 0x80000) >> 20);
		return reinterpret_cast<int (__stdcall*)(UnitStruct*, const int*)>(VA_CAN_LAND)(unit, at);
	}

	int __stdcall CanStandAt(const UnitDefStruct* def, int number, int square, int layer)
	{
		const UnitStruct* unit = UnitAt(number & 0xFFFF);
		if (Carries(unit))
			Unfile(unit, (short)square, (short)(square >> 16));
		return reinterpret_cast<int (__stdcall*)(const UnitDefStruct*, int, int, int)>(VA_CAN_STAND_AT)(def, number, square, layer);
	}

	// A unit's own squares again: what it carries out of them, then the engine's own clearing and
	// filing, as its placement does them when a unit changes square (0x48AA6A..0x48AAA0).
	void Refile(UnitStruct* unit)
	{
		typedef void (__stdcall* UnitFn)(UnitStruct*);
		Unfile(unit, unit->XGridPos, unit->YGridPos);
		reinterpret_cast<UnitFn>(VA_UNFILE)(unit);
		reinterpret_cast<UnitFn>(VA_FILE)(unit);
	}

	// Over water the landing order comes down to the ground under the sea (0x40F490..0x40F4A6:
	// the ground's height less the sea's, given to the goal at 0x40F4AD), and a unit that floats
	// is put on the water once it has landed (0x48A938..0x48A960): it would dive to the sea bed
	// and come up again. A Lua unit that floats comes down to its waterline. Reached over water
	// alone; ebp the unit, ebx its place. The call in the bytes is made here and never replayed.
	const DWORD VA_LAND_HEIGHT = 0x0040F490u, VA_LAND_HEIGHT_DONE = 0x0040F4AAu;
	const BYTE kLandHeight[] = { 0x53, 0xE8, 0xDA, 0x5B, 0x07, 0x00 };         // push ebx; call 0x485070
	std::unique_ptr<InlineSingleHook> s_landHook;
	int __stdcall LandHeightRouter(PInlineX86StackBuffer regs)
	{
		const UnitStruct* unit = reinterpret_cast<const UnitStruct*>(regs->Ebp);
		const UnitDefStruct* def = unit ? unit->UnitType : NULL;
		int height = GetPosHeight(reinterpret_cast<Position_Dword*>(regs->Ebx))
			- (*TAmainStruct_PtrPtr)->SeaLevel;
		if (def && (def->UnitTypeMask_0 & UNITINFOMASK_0::floater) && height < -(int)def->waterline && Moved(unit))
			height = -(int)def->waterline;
		regs->Eax = height;
		regs->rtnAddr_Pvoid = reinterpret_cast<LPVOID>(VA_LAND_HEIGHT_DONE);
		return X86STRACKBUFFERCHANGE;
	}

	// ---- a builder that guards a unit which builds on its pieces ----
	// A guard helps with what the unit it guards builds by that unit's own build order (the assist,
	// 0x40654B on the ground and 0x40FEDC in the air: a MobileBuild or BuildingBuild head with a
	// frame). A Lua unit's builds are on its pieces and it has no such order, so the guard is given
	// its help here: a HelpBuild on one of the frames the unit carries, put first as the engine
	// puts it. Several guards spread over the frames by their own numbers. ebx the guard's node;
	// the guarder in edi (ground) or esi (air); ebp 0.
	const DWORD VA_ASSIST = 0x0040654Bu, VA_ASSIST_DONE = 0x0040667Fu, VA_AIR_ASSIST = 0x0040FEDCu, VA_AIR_ASSIST_DONE = 0x0041010Eu;
	const BYTE kAssist[] = { 0x8B, 0x43, 0x16, 0x8B, 0x48, 0x5C };          // mov eax,[ebx+0x16]; mov ecx,[eax+0x5C]
	const BYTE kAirAssist[] = { 0x8B, 0x53, 0x16, 0x8B, 0x42, 0x5C };       // mov edx,[ebx+0x16]; mov eax,[edx+0x5C]
	std::unique_ptr<InlineSingleHook> s_assistHook, s_airAssistHook;

	bool Assist(UnitStruct* guarder, UnitOrdersStruct* guard, const char* help)
	{
		const TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
		UnitStruct* target = guard ? guard->AttackTargat : NULL;
		if (!guarder || !target || !guarder->UnitType || !target->UnitType || !s_lua[(uint16_t)target->UnitInGameIndex])
			return false;
		const Unit* u = LuaOf(target);
		if (!u || !(guarder->UnitType->UnitTypeMask_0 & UNITINFOMASK_0::builder) || !(target->UnitType->UnitTypeMask_0 & UNITINFOMASK_0::builder))
			return false;
		UnitStruct* frames[UG_JOBS];
		int count = 0, walked = 0;
		for (UnitStruct* c = NextCarried(target, NULL); c && count < UG_JOBS && walked < UG_UNIT_IDS; c = NextCarried(target, c), walked++)
		{
			const int job = JobAt(u, (uint16_t)c->UnitInGameIndex);
			if (Unfinished(c) && c != guarder && !(job >= 0 && u->jobs[job].paused))    // a build the script paused is no one's to work on
				frames[count++] = c;
		}
		if (!count)
			return false;
		UnitStruct* frame = frames[(uint16_t)guarder->UnitInGameIndex % count];
		int action = 0;
		reinterpret_cast<ActionNamedFn>(VA_ACTION_NAMED)(&action, help);
		void* block = (action & 0xFF) ? malloc_SafeWay(sizeof(UnitOrdersStruct)) : NULL;
		if (!block)
			return false;
		reinterpret_cast<OrderGoalFn>(VA_ORDER_GOAL)(guard, NULL);          // the guard's own walk ends, as at 0x40662E
		UnitOrdersStruct* node = reinterpret_cast<OrderMakeFn>(VA_ORDER_MAKE)(block, action & 0xFF, frame,
			reinterpret_cast<const int*>(&frame->XPos__), 0, 0, 0);
		reinterpret_cast<OrderFirstFn>(VA_ORDER_FIRST)(guarder, node);
		return true;
	}

	int __stdcall AssistRouter(PInlineX86StackBuffer regs)
	{
		if (!Assist(reinterpret_cast<UnitStruct*>(regs->Edi), reinterpret_cast<UnitOrdersStruct*>(regs->Ebx), kHelpBuild))
			return 0;
		regs->Ebp = 0;
		regs->rtnAddr_Pvoid = reinterpret_cast<LPVOID>(VA_ASSIST_DONE);     // the guard waits on nothing and answers 3
		return X86STRACKBUFFERCHANGE;
	}

	int __stdcall AirAssistRouter(PInlineX86StackBuffer regs)
	{
		if (!Assist(reinterpret_cast<UnitStruct*>(regs->Esi), reinterpret_cast<UnitOrdersStruct*>(regs->Ebx), kAirHelpBuild))
			return 0;
		regs->Ebp = 0;
		regs->rtnAddr_Pvoid = reinterpret_cast<LPVOID>(VA_AIR_ASSIST_DONE);
		return X86STRACKBUFFERCHANGE;
	}

	// Its player's commander, by the engine's own test: the engine ends that player's game with such a
	// unit, by whatever it leaves (0x48667E).
	typedef int (__stdcall *CommanderFn)(const UnitStruct* unit);
	const DWORD VA_COMMANDER = 0x00486460u;
	// The same of the unit were it of that type: the test reads the unit's type and player alone.
	bool Commands(const UnitStruct* unit, const UnitDefStruct* def)
	{
		UnitStruct as;
		memset(&as, 0, sizeof as);
		as.UnitType = const_cast<UnitDefStruct*>(def);
		as.Owner_PlayerPtr0 = unit->Owner_PlayerPtr0;
		return reinterpret_cast<CommanderFn>(VA_COMMANDER)(&as) != 0;
	}

	// self:Become: a finished unit of another type is made where the unit is and takes what it
	// has: its health in proportion, its heading, its kills, its move and fire states, every unit
	// it carries (each to the piece of the same name), its builds, its queue and the units known
	// as built by it. The unit itself leaves at the end of its tick, by the damage that takes a
	// unit away with no wreck and no Killed (30000 of kind 9, as RemoveBuilt). Made and removed by
	// the engine's own calls, both reach the other machines as any unit's making and death do.
	int UG Become(void* u, const char* name, char* why)
	{
		enum { kCarried = 64 };
		UnitStruct* unit = UnitOf(u);
		Unit* self = Of(u);
		const UnitDefStruct* def = unit ? unit->UnitType : NULL;
		const UnitDefStruct* made = LuaFacts::Type(name);
		const int type = TypeOf(made);
		if (!unit || !def)
			return Why(why, "the unit is gone"), 0;
		if (!made || !type)
			return Why(why, "there is no such unit"), 0;
		if (!(unit->UnitSelected & UnitAlive_State) || (unit->UnitSelected & UnitDying_State) || Unfinished(unit))
			return Why(why, "the unit is not finished itself"), 0;
		if (unit->TransporterUnit_p)
			return Why(why, "a unit that is carried stays what it is"), 0;
		if (Paralysed(unit))                // the new unit would not be
			return Why(why, "the unit is paralysed"), 0;
		if (self->leaving)
			return Why(why, kTaken), 0;
		if (reinterpret_cast<CommanderFn>(VA_COMMANDER)(unit))
			return Why(why, "the unit is its player's commander: the game would take it for dead"), 0;
		if (s_becoming)
			return Why(why, kBecoming), 0;
		if ((unit->UnitSelected & UnitLayer_Mask) == UnitLayer_Air)      // a new unit is made standing: one in the air would hang there
			return Why(why, "the unit is in the air: it becomes another on the ground or the water"), 0;
		UnitStruct* carried[kCarried];
		int pieces[kCarried], count = 0;
		for (UnitStruct* c = NextCarried(unit, NULL); c; c = NextCarried(unit, c))
		{   // each unit it carries goes to the piece of the same name, one out of sight stays so
			if (count == kCarried)
				return Why(why, "a unit that carries more than %d units stays what it is", kCarried), 0;
			const char* piece = UgHostPieceName(self->host, c->CarrierPiece);
			pieces[count] = c->CarrierPiece < 0 ? -1 : UgHostTypePiece(made->UnitName, piece);
			if (pieces[count] == -2 || (c->CarrierPiece < 0 && UgHostTypePiece(made->UnitName, NULL) == -2))
				return Why(why, "%.31s runs no Lua script: it cannot take what the unit carries", made->UnitName), 0;
			if (c->CarrierPiece >= 0 && (pieces[count] < 0 || pieces[count] > 126))
				return Why(why, "%.31s has no piece %.31s among its first 127, for what the unit carries there", made->UnitName, piece ? piece : "of that number"), 0;
			carried[count++] = c;
		}
		if ((self->jobCount || self->queueCount) && UgHostTypePiece(made->UnitName, NULL) == -2)
			return Why(why, "%.31s runs no Lua script: it cannot take what the unit builds", made->UnitName), 0;
		int at[3];
		PlaceOf(unit, at);
		s_becoming = true;
		UnitStruct* next = UNITS_CreateUnit(unit->cOwnerID, type, at[0], at[1], at[2], true, 1, 0);
		s_becoming = false;
		if (!next)
			return Why(why, "the game made no %.31s: the player has no room for another unit", made->UnitName), 0;
		Unit* heir = LuaOf(next);
		next->Turn.Y = unit->Turn.Y;
		if (def->nMaxHP > 0)
		{
			const long long health = (long long)unit->Health * made->nMaxHP / def->nMaxHP;
			next->Health = (short)(health < 1 ? 1 : health > made->nMaxHP ? made->nMaxHP : health);
		}
		next->Kills = unit->Kills;
		next->UnitSelected = (next->UnitSelected & ~(unsigned)UnitStanding_State) | (unit->UnitSelected & UnitStanding_State);
		for (int i = 0; i < count; i++)
		{
			// In one call: the engine takes it off the old unit itself (0x48AC23), and the other machines
			// see it on no unit in between, which would be an extension lost. Out of sight where the new type's .cob names a piece its model has not
			reinterpret_cast<AttachFn>(VA_ATTACH)(carried[i], next, heir && !HasPiece(heir, pieces[i]) ? -1 : pieces[i], 1);
		}
		const uint16_t from = (uint16_t)unit->UnitInGameIndex, to = (uint16_t)next->UnitInGameIndex;
		if (heir)
		{   // its builds go on under the new unit, and its queue waits there
			memcpy(heir->jobs, self->jobs, sizeof self->jobs);
			memcpy(heir->queue, self->queue, sizeof self->queue);
			heir->jobCount = self->jobCount;
			heir->queueCount = self->queueCount;
			heir->askAt = 0;
			heir->after = from;
		}
		if (unit->UnitSelected & UnitSelected_State)
		{   // the player had it selected: the new unit is, and the orders' and the build menu's pages are its own
			unit->UnitSelected &= ~(unsigned)UnitSelected_State;
			next->UnitSelected |= UnitSelected_State;
			reinterpret_cast<RelabelFn>(VA_PAGES)(next);
		}
		self->jobCount = self->queueCount = 0;
		self->leaving = true;
		return to;
	}

	// ---- a unit's forms (script.forms) ----
	// self:Become(form): the unit goes on as another type's unit, in its own place in the unit array,
	// with its script, its number, its orders, its speed and what it carries. The engine writes a
	// unit's type as it makes the unit and as it lets it go, and nowhere else (0x485A75, 0x486086,
	// 0x4862A2, 0x486DC7), so what it makes of the type there is made again here:
	//   the footprint, the squares and three state bits (0x485A40); the weapon slots (0x49E070);
	//   the mover (0x43DC00), in the memory it has, once its course has ended (0x43DD10);
	//   its sight, which the engine takes away by the radius of the type the unit then has (0x482090).
	// Its orders are made again on the new mover, which holds the goal of the old one's no more. Every
	// form has one model (GiveForm), so the script object and the pieces stay as they are.
	//
	// The other machines are told by the engine itself. The owner's 0x2C has a unit's type beside its
	// number, and where it is another than the copy's the engine kills the copy and makes one new
	// (0x48BA00, 0x48B497): Changed() changes the copy instead, before the message goes on to it.
	typedef void (__stdcall *OfUnitFn)(UnitStruct* unit);
	const DWORD VA_MOVER_MAKE = 0x0043DC00u, VA_COURSE_END = 0x0043DD10u, VA_SET_LAYER = 0x0043D210u, VA_SLOTS_MAKE = 0x0049E070u,
	            VA_SIGHT_AWAY = 0x00482090u, VA_SIGHT_NEW = 0x00482AC0u;
	const unsigned kCloakWanted = 0x800, kAvailable = 0x800000, kOnOff = 4, kCanAttack = 0x10;

	double Eased(const Unit* u, double from, double to)
	{
		const double t = (double)((*TAmainStruct_PtrPtr)->GameTime - u->blendAt + 1) / u->blendTicks;
		return t >= 1 ? to : from + (to - from) * t * t * (3 - 2 * t);
	}

	void __stdcall HeightOf(UnitStruct* unit)
	{
		Unit* u = Moved(unit);
		const bool blends = u && u->blendTicks && (*TAmainStruct_PtrPtr)->GameTime - u->blendAt < u->blendTicks;
		const bool air = (unit->UnitSelected & UnitLayer_Mask) == UnitLayer_Air;
		if (blends && !air)
			unit->UnitSelected |= UnitTerrainConform_State;       // also for a unit that stands still, which the engine does not fit again
		reinterpret_cast<OfUnitFn>(VA_HEIGHT)(unit);
		if (!blends)
		{
			if (u)
				u->blendTicks = 0;
			return;
		}
		int* const at = PlaceIn(unit);
		if (!air)                       // an aircraft climbs by itself; its bank is set anew each tick, by its type's BankScale
			at[1] = (int)Eased(u, u->blendHeight, at[1]);
		// a turn from the one to the other the short way round
		unit->Turn.X = (unsigned short)(u->blendPitch + (int)Eased(u, 0, (short)((unsigned short)unit->Turn.X - (unsigned short)u->blendPitch)));
		unit->Turn.Z = (unsigned short)(u->blendBank + (int)Eased(u, 0, (short)((unsigned short)unit->Turn.Z - (unsigned short)u->blendBank)));
	}

	// The orders that move a unit, on the ground or the water and in the air; null: there is none like it.
	const char* const kMoveOrders[][2] = {
		{ "Move_Ground", "VTOL_Move" }, { "Patrol", "VTOL_Patrol" }, { "Follow_Ground", "VTOL_Follow" }, { "RepairPatrol", "VTOL_RepairPatrol" },
		{ "HelpBuild", "VTOL_HelpBuild" }, { "RepairUnit", "VTOL_RepairUnit" }, { "Reclaim", "VTOL_Reclaim" }, { "ReclaimUnit", "VTOL_ReclaimUnit" },
		{ "MobileBuild", "VTOL_MobileBuild" }, { "Ground_Pickup", "VTOL_Pickup" }, { "Ground_Unload", "VTOL_Unload" },
		{ "Capture", NULL }, { "Resurrect", NULL }, { "Teleport", NULL }, { "Park", NULL }, { "AttackSpecial", NULL }, { "Attack_Kamikaze", NULL },
		{ NULL, "VTOL_Landing" }, { NULL, "VTOL_LandIfCan" }, { NULL, "VTOL_Evade" }, { NULL, "VTOL_SeekAttack" }, { NULL, "VTOL_SeekGuard" } };
	const char* const kAttackOrders[] = { "Attack_NoMove", "Attack_Chase", "Suppress", "AirStrike", "AirToAir", "AirToGround", "AirToGroundHover" };

	const char* OrderName(int action)
	{
		const COBHandle* begin = COBSciptHandler_Begin ? *COBSciptHandler_Begin : NULL;
		const COBHandle* end = COBSciptHandler_End ? *COBSciptHandler_End : NULL;
		return begin && action > 0 && action < end - begin && begin[action].technicalName ? begin[action].technicalName : "";
	}
	int ActionNamed(const char* name)
	{
		int action = 0;
		reinterpret_cast<ActionNamedFn>(VA_ACTION_NAMED)(&action, name);
		return action & 0xFF;
	}
	bool Attacks(int action)
	{
		for (const char* name : kAttackOrders)
			if (!_stricmp(name, OrderName(action)))
				return true;
		return false;
	}

	// One of the unit's orders while it changes: the node itself when no mover has a part in it (a
	// wait, a self-destruct that counts down), else what a new one is made of.
	struct KeptOrder
	{
		UnitOrdersStruct* node;
		bool attacks, went;
		int action, param[3], at[3], moves;     // moves: its row in kMoveOrders, -1 for none
		short leash[4];
		uint16_t target;
	};

	void TakeOrders(Unit* u, UnitStruct* unit, std::vector<KeptOrder>& kept)
	{
		UnitOrdersStruct** link = Went(u, unit);
		const UnitOrdersStruct* went = link ? *link : NULL;
		while (UnitOrdersStruct* node = unit->UnitOrders)
		{
			KeptOrder k = {};
			k.action = node->COBHandler_index;
			k.attacks = Attacks(k.action);
			k.moves = -1;
			for (int i = 0; i < (int)_countof(kMoveOrders); i++)
				for (const char* name : kMoveOrders[i])
					if (name && !_stricmp(name, OrderName(k.action)))
						k.moves = i;
			k.went = node == went;
			memcpy(k.at, &node->Pos, sizeof k.at);
			k.param[0] = (int)node->BuildUnitID;
			k.param[1] = node->BuildCount;
			k.param[2] = node->OrderParam3;
			memcpy(k.leash, &node->LeashOriginX, sizeof k.leash);
			k.target = node->AttackTargat ? (uint16_t)node->AttackTargat->UnitInGameIndex : 0;
			// The engine's own, for a unit with nothing to do: it gives the new type's. An order put first
			// on such a unit has the mark too (0x43ACF2), with the engine's still behind it.
			const bool own = (node->Order_State & 0x4000) != 0 && !node->NextOrder && !k.went;
			unit->UnitOrders = node->NextOrder;
			if (!own && !k.attacks && k.moves < 0)
				k.node = node;
			else
			{
				reinterpret_cast<OrderEndFn>(VA_ORDER_END)(node);
				free_SafeWay(node);
			}
			if (!own)
				kept.push_back(k);
		}
		u->went = NULL;
	}

	// The action of the same order for the type the unit now has, 0 where that has none.
	int ActionNow(UnitStruct* unit, const KeptOrder& k, UnitStruct* target, bool flew)
	{
		const UnitDefStruct* def = unit->UnitType;
		const bool flies = Flies(def);
		if (k.target && !target)
			return 0;
		if (k.attacks)
		{
			if (!(def->UnitTypeMask_1 & kCanAttack))
				return 0;
			if (flies == flew)
				return k.action;
			int action = 0;
			const char* found = reinterpret_cast<ActionForFn>(VA_ACTION_FOR)(&action, 3, unit, target, k.at);
			return found && Attacks((unsigned char)*found) ? (unsigned char)*found : 0;
		}
		const char* name = kMoveOrders[k.moves][flies ? 1 : 0];
		if (name && !_stricmp(kMoveOrders[k.moves][0] ? kMoveOrders[k.moves][0] : "", "MobileBuild") && target && Unfinished(target))
			name = flies ? kAirHelpBuild : kHelpBuild;      // it had begun: the frame stands there
		return name ? ActionNamed(name) : 0;
	}

	void GiveOrders(Unit* u, UnitStruct* unit, const std::vector<KeptOrder>& kept, bool flew)
	{
		for (size_t i = kept.size(); i-- > 0; )     // each goes first: the last of them first
		{
			const KeptOrder& k = kept[i];
			UnitOrdersStruct* node = k.node;
			if (!node)
			{
				UnitStruct* target = k.target ? UnitAt(k.target) : NULL;
				const int action = ActionNow(unit, k, target, flew);
				void* block = action ? malloc_SafeWay(sizeof(UnitOrdersStruct)) : NULL;
				if (!block)
					continue;
				node = reinterpret_cast<OrderMakeFn>(VA_ORDER_MAKE)(block, action, target, k.at, k.param[0], k.param[1], k.param[2]);
				memcpy(&node->LeashOriginX, k.leash, sizeof k.leash);
			}
			reinterpret_cast<OrderFirstFn>(VA_ORDER_FIRST)(unit, node);
			if (k.went)
			{
				u->went = node;
				u->wentAt = node->StartTime;
			}
		}
	}

	// Whether the unit may be of the type where it is now: it flies, or its footprint can stand there.
	bool FormFits(UnitStruct* unit, const UnitDefStruct* def, short grid[2])
	{
		const int* at = PlaceIn(unit);
		grid[0] = (short)((at[0] - (def->FootX << 19) + 0x80000) >> 20);
		grid[1] = (short)((at[2] - (def->FootY << 19) + 0x80000) >> 20);
		return Flies(def) || CanStandAt(def, (uint16_t)unit->UnitInGameIndex, (uint16_t)grid[0] | ((int)grid[1] << 16), 1);
	}

	void MakeSlots(Unit* u, UnitStruct* unit, const UnitDefStruct* was)
	{
		UnitWeaponSlot before[UG_WEAPONS];
		int had = 0;
		for (; had < UG_WEAPONS; had++)
		{
			const UnitWeaponSlot* s = SlotAt(unit, had);
			if (!s)
				break;
			before[had] = *s;
		}
		const UnitDefStruct* def = unit->UnitType;
		if (was->weapon1 == def->weapon1 && was->weapon2 == def->weapon2 && was->weapon3 == def->weapon3 && !MoreWeapons())
			return;
		reinterpret_cast<OfUnitFn>(VA_SLOTS_MAKE)(unit);
		for (int i = 0; i < UG_WEAPONS; i++)
		{
			UnitWeaponSlot* s = SlotAt(unit, i);
			if (i < had && s && s->Weapon == before[i].Weapon)
				*s = before[i];             // the same weapon: its reload, its stockpile and its target stay
			else
			{
				u->prefer[i] = u->chosen[i] = u->offered[i] = u->quiet[i] = 0;
				u->spot[i].set = false;
				if (s && WeaponAt(unit, i))
					Untarget(unit, i);
			}
		}
	}

	// The change itself. false: it was not made, and the unit is as it was.
	bool ChangeType(Unit* u, UnitStruct* unit, int type, int ticks)
	{
		const UnitDefStruct* was = unit->UnitType;
		UnitDefStruct* def = const_cast<UnitDefStruct*>(TypeAt(type));
		UnitMoverStruct* m = unit->Mover;
		short grid[2];
		if (!m || !def || !was || unit->TransporterUnit_p)
			return false;
		if (!FormFits(unit, def, grid) && Mine(u))      // a copy goes where its owner has it
			return false;
		const bool flies = Flies(def), flew = (unit->UnitSelected & UnitLayer_Mask) == UnitLayer_Air;
		std::vector<KeptOrder> kept;
		TakeOrders(u, unit, kept);
		const UnitMoverStruct moved = *m;
		const bool sight = ((*TAmainStruct_PtrPtr)->LosType & 2) != 0;     // as the death tests it (0x486838)
		if (sight)
			reinterpret_cast<OfUnitFn>(VA_SIGHT_AWAY)(unit);
		reinterpret_cast<OfUnitFn>(VA_UNFILE)(unit);
		reinterpret_cast<void (__thiscall*)(void*)>(VA_COURSE_END)(m);

		unit->UnitID = (short)type;
		unit->UnitType = def;
		if (was->nMaxHP > 0)
		{
			const long long health = (long long)unit->Health * def->nMaxHP / was->nMaxHP;
			unit->Health = (short)(health < 1 ? 1 : health > def->nMaxHP ? def->nMaxHP : health);
		}
		unit->SizeFootX = def->FootX;
		unit->SizeFootZ = def->FootY;
		unit->XGridPos = grid[0];
		unit->YGridPos = grid[1];
		unit->UnitSelected = (unit->UnitSelected & 0x3FFFFFFFu) | ((def->UnitTypeMask_0 & 0x200) << 21) | ((def->UnitTypeMask_0 & 0x10000) << 15);
		MakeSlots(u, unit, was);

		reinterpret_cast<void* (__thiscall*)(void*, UnitStruct*)>(VA_MOVER_MAKE)(m, unit);
		m->ClaimStamp = moved.ClaimStamp;
		memcpy(m->data2A, moved.data2A, sizeof m->data2A);
		u->blendAt = (*TAmainStruct_PtrPtr)->GameTime;
		u->blendTicks = ticks;
		u->blendHeight = PlaceIn(unit)[1];
		u->blendPitch = (short)unit->Turn.X;
		u->blendBank = (short)unit->Turn.Z;
		if (flies)
			reinterpret_cast<void (__thiscall*)(void*, UnitStruct*, int)>(VA_SET_LAYER)(m, unit, UnitLayer_Air);
		else if (flew && Mine(u) && !(def->UnitTypeMask_0 & UNITINFOMASK_0::activatewhenbuilt) && !(def->UnitTypeMask_1 & kOnOff))
			reinterpret_cast<StateBitsFn>(VA_STATE_BITS)(unit, STATE_ON, 0);    // flying alone had it on
		if (Mine(u) && !(def->UnitTypeMask_1 & UNITINFOMASK_1::cancloak))
			unit->UnitSelected &= ~kCloakWanted;       // as the player's own order to decloak (0x4030BE)
		unit->UnitSelected = (unit->UnitSelected & ~(unsigned)UnitLayer_Mask) | (flies ? UnitLayer_Air : 1u);
		memcpy(m->Velocity, moved.Velocity, sizeof m->Velocity);
		m->Speed = moved.Speed;
		if (flew && !flies)
		{   // what it had along the ground
			m->Velocity[1] = 0;
			m->Speed = (unsigned)sqrt((double)moved.Velocity[0] * moved.Velocity[0] + (double)moved.Velocity[2] * moved.Velocity[2]);
		}
		u->blendSpeed = (int)m->Speed;
		HookMover();                                // the top speed comes down with the rest

		reinterpret_cast<OfUnitFn>(VA_FILE)(unit);
		if (sight)
			reinterpret_cast<OfUnitFn>(VA_SIGHT_NEW)(unit);
		GiveOrders(u, unit, kept, flew);
		if (flies && Mine(u) && (!unit->UnitOrders || (unit->UnitOrders->Order_State & 0x4000)))
			GoFirst(u, unit, PlaceIn(unit));        // an aircraft without an order has no goal, and the other machines would leave it on the ground
		if (unit->UnitSelected & UnitSelected_State)
			reinterpret_cast<RelabelFn>(VA_PAGES)(unit);
		return true;
	}

	int UG Change(void* p, const char* name, double seconds, char* why)
	{
		UnitStruct* unit = UnitOf(p);
		Unit* u = Of(p);
		const UnitDefStruct* def = LuaFacts::Type(name);
		const int type = TypeOf(def);
		short grid[2];
		if (!unit || !unit->UnitType)
			return Why(why, "the unit is gone"), 0;
		if (!def || !type)
			return Why(why, "there is no such unit"), 0;
		if (!(unit->UnitSelected & UnitAlive_State) || (unit->UnitSelected & UnitDying_State) || Unfinished(unit))
			return Why(why, "the unit is not finished itself"), 0;
		if (unit->TransporterUnit_p)
			return Why(why, "a unit that is carried stays what it is"), 0;
		if (Paralysed(unit))
			return Why(why, "the unit is paralysed"), 0;
		if (u->leaving)
			return Why(why, kTaken), 0;
		if (type == (uint16_t)unit->UnitID)
		{   // it is that already: a change asked for earlier in this turn is not made
			u->changeTo = 0;
			return 1;
		}
		if (!unit->Mover)
			return Why(why, "the unit does not move"), 0;
		if (!(def->UnitTypeMask_0 & kAvailable))
			return Why(why, "%.31s is not in this game", def->UnitName), 0;
		if (def->buildLimit != -1)
		{   // as the engine counts them for a new one (0x485FB0..0x485FE4)
			const PlayerStruct* owner = OwnerOf(unit);
			int count = 0;
			for (const UnitStruct* other = owner ? owner->Units : NULL; other && other <= owner->UnitsAry_End; other++)
				count += (uint16_t)other->UnitID == type;
			if (count >= def->buildLimit)
				return Why(why, "the player can have %d of %.31s", def->buildLimit, def->UnitName), 0;
		}
		if (!FormFits(unit, def, grid))
			return Why(why, "%.31s cannot stand here", def->UnitName), 0;
		u->changeTo = type;
		u->changeTicks = (int)(seconds * 30 + 0.5);
		return 1;
	}

	// A type that a script names as a form of its unit runs the script from here on: a unit made as
	// that form, or loaded from a saved game as it, is the same unit.
	int UG GiveForm(int kind, const char* name, const char* unit, char* why)
	{
		const UnitDefStruct *main = LuaFacts::Type(name), *form = LuaFacts::Type(unit);
		if (!main || !form || !TypeOf(main) || !TypeOf(form))
			return Why(why, "there is no such unit"), 0;
		if (main->bmcode != 1 || form->bmcode != 1)
			return Why(why, "%.31s is a building, and only a unit that moves has forms", main->bmcode != 1 ? main->UnitName : form->UnitName), 0;
		// refused here and not at the change: every commander of the type would run this script
		for (const RaceSideData& side : (*TAmainStruct_PtrPtr)->RaceSideDataAry)
			if (!_stricmp(main->UnitName, side.commanderUnitName) || !_stricmp(form->UnitName, side.commanderUnitName))
				return Why(why, "the game knows a commander by its type: one stays what it is, and no other unit becomes one"), 0;
		if (_strnicmp(main->ObjectName, form->ObjectName, sizeof main->ObjectName))
			return Why(why, "its model is %.31s and not %.31s: the forms of a unit have one model", form->ObjectName, main->ObjectName), 0;
		if (main == form)
			return 1;
		const char* no = CobInterpreter::ShareLua((unsigned)TypeOf(main), (unsigned)TypeOf(form), kind);
		if (no)
			Why(why, "%s", no);
		return no == NULL;
	}

	void UG Became(int id, int old, int health)         // on every machine; on the one that decides, right after Become
	{
		UnitStruct* unit = UnitAt(id);
		if (!unit || !unit->UnitType)
			return;
		if (Unfinished(unit))
		{   // the engine makes every copy of another machine's unit unfinished, and no message says that
			// one made whole is not: the owner's round robin would, up to a minute later (0x486299, 0x48B200)
			const int most = unit->UnitType->nMaxHP;
			unit->Nanoframe = 0.0f;
			unit->Health = (short)(health < 1 ? 1 : health > most ? most : health);
		}
		const UnitStruct* before = UnitAt(old);
		if (!before || before == unit || before->cOwnerID != unit->cOwnerID)
			return;
		Unit* heir = LuaOf(unit);
		PassBuilt(old, heir ? id : 0);
		LuaDrones::Passed(old, id, heir ? heir->host : NULL);
		if (heir)
			heir->built = true;
	}

	// Another machine's unit builds this one on a piece. What is carried unfinished is known for that
	// without a word (Record), but a quick build is finished before this machine hears of it at all.
	void UG Begun(int from, int id)
	{
		const UnitStruct* unit = UnitAt(from);
		const UnitStruct* built = UnitAt(id);
		if (unit && (!built || built->cOwnerID == unit->cOwnerID))
			s_builtBy[id] = (uint16_t)from;
	}

	// A unit another has taken the place of leaves the game.
	void Leave(UnitStruct* unit)
	{
		for (int n = 0; n < 8 && (unit->UnitSelected & UnitAlive_State) && !(unit->UnitSelected & UnitDying_State); n++)
			reinterpret_cast<DamageFn>(VA_DAMAGE)(unit, unit, 30000, 9, 0);
	}

	int UG Build(void* u, const char* name, int piece, char* why)
	{
		UnitStruct* unit = UnitOf(u);
		if (!unit || !s_bays)
			return Why(why, "this game builds nothing on a unit's pieces"), 0;
		return StartJob(Of(u), unit, TypeOf(LuaFacts::Type(name)), piece, false, why);
	}

	int UG JobDoes(void* u, int id, int what, double value, char* why)
	{
		UnitStruct* unit = UnitOf(u);
		const int i = unit ? JobAt(Of(u), id) : -1;
		if (i < 0)
			return Why(why, "it is not under construction on this unit"), 0;
		if (what == UG_JOB_SPEED)
			Of(u)->jobs[i].speed = (float)(value < 0 ? 0 : value > 1 ? 1 : value);
		else
			Of(u)->jobs[i].paused = value != 0;
		return 1;
	}

	int UG Queued(void* u, UgQueued* out, int room)
	{
		const Unit* unit = Of(u);
		for (int i = 0; i < unit->queueCount && i < room; i++)
		{
			const UnitDefStruct* def = TypeAt(unit->queue[i].type);
			strncpy_s(out[i].name, def ? def->UnitName : "", _TRUNCATE);
			out[i].count = unit->queue[i].count;
		}
		return unit->queueCount;
	}

	// How far from the unit its script may set a unit down: its build distance, and a hundred map pixels at least.
	int Reach(const UnitStruct* unit)
	{
		const int built = unit->UnitType ? unit->UnitType->builddistance : 0;
		return built > 100 ? built : 100;
	}

	// Whether the unit can be set down with its middle at the place: its movement class can stand
	// on every map square it would cover (0x47DFC0, the rule its own moves go by: the water's depth
	// and the slope, and no feature or building in the way), and no other unit is on one.
	// COB's drop-unit asks 0x47DB70 (at 0x481412), which goes by the unit file's water depths
	// and so refuses a hovercraft over water; and it asks about the square the unit last moved
	// to by itself, which for a unit built on a piece is where it was begun.
	bool CanStand(const UnitStruct* cargo, int x, int z)
	{
		const TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
		const UnitDefStruct* def = cargo->UnitType;
		// the map square of the type's corner, as the engine counts it from a place (0x48AA0C..0x48AA32)
		const int cx = (x - (def->FootX << 19) + 0x80000) >> 20, cz = (z - (def->FootY << 19) + 0x80000) >> 20;
		if (!ta || !ta->FeatureMap || !def->movementclass || def->FootX <= 0 || def->FootY <= 0 || cx < 0 || cz < 0
			|| cx + def->FootX >= ta->FeatureMapSizeX || cz + def->FootY >= ta->FeatureMapSizeY)
			return false;
		return reinterpret_cast<CanStandFn>(VA_CAN_STAND)(def->movementclass, cx, cz, def->FootX, def->FootY)
			&& SquaresFree(def, cx, cz, cargo->UnitInGameIndex);
	}

	// A unit the unit carries is set down: where its piece holds it, or at the point, on the ground
	// or the sea there, and only where it can stand. An aircraft is let go where it is, and flies.
	int UG SetDown(void* u, int other, const double* xz, char* why)
	{
		UnitStruct* unit = UnitOf(u);
		UnitStruct* cargo = UnitAt(other);
		const TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
		if (!unit || !cargo || cargo->TransporterUnit_p != unit || !cargo->UnitType)
			return Why(why, "this unit does not carry it"), 0;
		if (Unfinished(cargo))
			return Why(why, "it is not finished"), 0;
		const UnitDefStruct* def = cargo->UnitType;
		const bool flies = (def->UnitTypeMask_0 & UNITINFOMASK_0::canfly) != 0;
		int at[3];
		PlaceOf(cargo, at);
		if (xz)
		{
			const double dx = xz[0] - unit->XPos, dz = xz[1] - unit->YPos;
			const int reach = Reach(unit);
			if (!(xz[0] >= 0 && xz[1] >= 0 && xz[0] < 32767 && xz[1] < 32767))
				return Why(why, "the point is not on the map"), 0;
			if (dx * dx + dz * dz > (double)reach * reach)
				return Why(why, "the point is out of reach: over %d map pixels from the unit", reach), 0;
			at[0] = (int)(xz[0] * 65536.0);
			at[2] = (int)(xz[1] * 65536.0);
		}
		if (!flies)
		{
			if (!CanStand(cargo, at[0], at[2]))
				return Why(why, xz ? "%.31s cannot stand there" : "%.31s cannot stand under its piece", def->UnitName), 0;
			const int ground = CobInterpreter::Get(Of(u)->cob, 16, (at[0] & ~0xFFFF) | ((at[2] >> 16) & 0xFFFF), 0, 0, 0);
			const int sea = ta ? ta->SeaLevel << 16 : 0;
			at[1] = ground > sea ? ground : sea;
		}
		reinterpret_cast<AttachFn>(VA_ATTACH)(cargo, NULL, -1, 1);
		if (cargo->TransporterUnit_p)
			return Why(why, "the game did not let it go"), 0;
		if (xz || !flies)
			reinterpret_cast<PlaceFn>(VA_PLACE)(cargo, at[0], at[1], at[2], 1);
		return 1;
	}

	// The layer of a nano spray from a unit to one that stands on it. The engine's is 6, drawn before
	// every unit that is not on the ground (0x469B18, 0x469BA3), so all of it would lie under the
	// hull of a carrier in the air: for that one it is 8, the next layer after them (0x469BD7).
	int SprayLayer(const UnitStruct* carrier) { return (carrier->UnitSelected & UnitLayer_Mask) != 1 ? 8 : 6; }

	// The spray over an aircraft under repair on a Lua unit's pad (SelfRepair, 0x4025AE): the
	// engine's, in the layer above. Its order is at [esp+0x3C] behind the call, the pad's unit in it.
	int __stdcall PadSprayLayer(const UnitOrdersStruct* order)
	{
		const UnitStruct* pad = order->AttackTargat;
		return pad && LuaOf(pad) ? SprayLayer(pad) : 6;
	}
	__declspec(naked) void PadSpray()
	{
		__asm
		{
			push dword ptr [esp + 0x4C]
			call PadSprayLayer
			mov [esp + 0x0C], eax
			mov eax, VA_SPRAY
			jmp eax
		}
	}

	// The nano spray of one build step, as the factory's order makes it (0x402A16..0x402ABD).
	void Spray(UnitStruct* unit, const UnitStruct* frame)
	{
		int from[3] = { 0, 0, 0 };
		const int* bounds = reinterpret_cast<const int*>(&frame->UnitType->__X_Width);  // six dwords from def +0x15E
		int at[3];
		PlaceOf(frame, at);
		int box[6] = { at[0] + bounds[0], at[1], at[2] + bounds[2], at[0] + bounds[3], at[1] + bounds[4], at[2] + bounds[5] };
		reinterpret_cast<NanoFromFn>(VA_NANO_FROM)(unit, from);
		reinterpret_cast<SprayFn>(VA_SPRAY)(from, box, SprayLayer(unit));
	}

	void Relabel(UnitStruct* unit) { reinterpret_cast<RelabelFn>(VA_RELABEL)(unit); }

	// The unit's building bit follows its builds: on with the first, which starts the script's
	// StartBuilding on every machine, and off after the last, which starts StopBuilding
	// (0x48B090 with 8, as the factory's order calls it at 0x4029B0 and 0x402B1B). False when the
	// unit went in the call.
	bool BuildingBit(Unit* u, UnitStruct* unit)
	{
		const bool building = u->jobCount > 0;
		if (building == u->building)
			return true;
		u->building = building;
		reinterpret_cast<StateBitsFn>(VA_STATE_BITS)(unit, STATE_BUILDING, building);
		return UnitOf(u) != NULL;
	}

	// A build that is over leaves the list: its unit finished, by this unit or one that helped; or gone.
	void Reap(Unit* u, UnitStruct* unit)
	{
		for (int i = u->jobCount - 1; i >= 0; i--)
		{
			const UnitStruct* frame = UnitAt(u->jobs[i].id);
			if (frame && frame->TransporterUnit_p == unit && Unfinished(frame))
				continue;
			u->jobs[i] = u->jobs[--u->jobCount];
			u->askAt = 0;
			Relabel(unit);
		}
	}

	// The extension the unit has on the piece, finished or not: one it built there itself.
	UnitStruct* ExtensionOn(const UnitStruct* unit, int piece)
	{
		UnitStruct* on = OnPiece(unit, piece);
		return on && s_builtBy[(uint16_t)on->UnitInGameIndex] == unit->UnitInGameIndex ? on : NULL;
	}

	// ---- attacking with the guns on the hardpoints ----
	// A unit with hardpoints and no Aim of its own fights with its extensions' guns alone, so it can
	// attack only while a finished one has a weapon. The engine asks the type (def+0x245 bit 4,
	// canattack), which says the same of every unit of it for good. At each place where it reads the
	// flags to offer or give an attack, such a unit's bit is read as clear while it has no gun:
	//   0x41B3F6  the orders page: which buttons the selected units light
	//   0x43E512, 0x43E545  the pointer: over a target with no order picked, and with Attack picked
	//   0x43F154  the order itself, for the player, the AI and a unit that reacts to a shot
	//   0x43FA00, 0x43FE39  the order a plain click gives, in the two mouse settings
	bool Unarmed(const UnitStruct* unit)
	{
		const Unit* u = s_bays && unit ? LuaOf(unit) : NULL;
		if (!u || (UgHostAsks(u->host) & (UG_ASKS_HARD | UG_ASKS_AIM)) != UG_ASKS_HARD)
			return false;
		for (int h = 0, piece; (piece = UgHostHardpointPiece(u->host, h)) >= 0; h++)
		{
			UnitStruct* on = UgHostHolds(u->host, piece) == UG_HOLDS_EXTENSION ? ExtensionOn(unit, piece) : NULL;
			for (int i = 0; on && !Unfinished(on) && i < 3; i++)
				if (WeaponAt(on, i))
					return false;
		}
		return true;
	}

	const int CANATTACK = 0x10;
	int FlagsFor(const void* unit, DWORD def)
	{
		const int flags = *reinterpret_cast<const int*>(def + 0x245);
		return Unarmed(static_cast<const UnitStruct*>(unit)) ? flags & ~CANATTACK : flags;
	}
	const void* OnStack(PInlineX86StackBuffer regs, int at) { return *reinterpret_cast<void**>(regs->Esp + at); }

	// Each does the load it stands on, and the engine goes on behind it.
	int __stdcall AttackButtonRouter(PInlineX86StackBuffer regs)
	{
		regs->Edi = FlagsFor(reinterpret_cast<const void*>(regs->Ecx), regs->Esi);
		return X86STRACKBUFFERCHANGE;
	}
	int __stdcall PointerRouter(PInlineX86StackBuffer regs)
	{
		regs->Eax = FlagsFor(OnStack(regs, 0x1C), regs->Ecx);
		return X86STRACKBUFFERCHANGE;
	}
	int __stdcall AttackOrderRouter(PInlineX86StackBuffer regs)
	{
		if (!Unarmed(reinterpret_cast<const UnitStruct*>(regs->Ebp)))
			return 0;
		regs->rtnAddr_Pvoid = reinterpret_cast<LPVOID>(0x004401DCu);        // as for a type without canattack
		return X86STRACKBUFFERCHANGE;
	}
	int __stdcall PlainOrderRouter(PInlineX86StackBuffer regs)
	{
		regs->Ecx = FlagsFor(OnStack(regs, 0x1C), regs->Esi);
		return X86STRACKBUFFERCHANGE;
	}
	int __stdcall PlainOrderRouter2(PInlineX86StackBuffer regs)
	{
		regs->Ecx = FlagsFor(OnStack(regs, 0x1C), regs->Edx);
		return X86STRACKBUFFERCHANGE;
	}
	const struct AttackSite { DWORD at; int size; BYTE bytes[7]; InlineX86HookRouter router; } kAttackSites[] = {
		{ 0x0041B3F6u, 6, { 0x8B, 0xBE, 0x45, 0x02, 0x00, 0x00 }, AttackButtonRouter },
		{ 0x0043E512u, 6, { 0x8B, 0x81, 0x45, 0x02, 0x00, 0x00 }, PointerRouter },
		{ 0x0043E545u, 6, { 0x8B, 0x81, 0x45, 0x02, 0x00, 0x00 }, PointerRouter },
		{ 0x0043F154u, 7, { 0xF6, 0x86, 0x45, 0x02, 0x00, 0x00, 0x10 }, AttackOrderRouter },
		{ 0x0043FA00u, 6, { 0x8B, 0x8E, 0x45, 0x02, 0x00, 0x00 }, PlainOrderRouter },
		{ 0x0043FE39u, 6, { 0x8B, 0x8A, 0x45, 0x02, 0x00, 0x00 }, PlainOrderRouter2 },
	};
	std::unique_ptr<InlineSingleHook> s_attackHooks[_countof(kAttackSites)];

	// The engine's health bar for one unit (0x469CB9), unless its script or its host's hid it. The reload
	// bar TADR draws a few bytes before the call (ReloadBars, 0x469CB1) and the group number after
	// it are not this call's. Drawing only.
	void __stdcall HealthBarOf(OFFSCREEN* ctx, UnitStruct* unit, int x, int y)
	{
		if (!s_noBar[(uint16_t)unit->UnitInGameIndex])
			reinterpret_cast<void (__stdcall *)(OFFSCREEN*, UnitStruct*, int, int)>(VA_HEALTH_BAR)(ctx, unit, x, y);
	}

	// The shadow's shape for a unit that moves (0x45958C). As the engine draws the unit's body with
	// what it carries (0x459604..0x4596DD): the scratch frame grown to hold it all (0x4589C0), each
	// carried unit's picture made anew (0x4586A0) and painted in at its place (0x4B90A0), and then the
	// whole made black (0x4B96A0) as 0x45A470 does. Drawing only.
	void __stdcall Shadow(unsigned char* draw, void* composite, Object3doStruct* model)
	{
		typedef void (__thiscall *ShapeFn)(void* draw, void* composite);
		typedef void (__thiscall *GrowFn)(void* draw, void* composite, Object3doStruct* model);
		typedef void (__thiscall *PictureFn)(void* draw, Object3doStruct* model, int how, int color);
		typedef void (__stdcall *MergeFn)(void* from, void* to, int x, int y, int height);
		typedef void (__stdcall *BlackFn)(void* frame);
		const UnitStruct* unit = model->ThisUnit;
		const auto shown = [](const UnitStruct* c) { return !(c->UnitSelected & 0x20000) && !Unfinished(c) && c->Object3do; };      // the engine's own skip (0x459657)
		bool any = false;
		if (s_bays && LuaOf(unit))
			for (const UnitStruct* c = unit->FirstTransportedUnit_p; c && !any; c = c->pNextUnitInSortBucket)
				any = shown(c);
		if (!any)
		{
			reinterpret_cast<ShapeFn>(0x0045A470u)(draw, composite);
			return;
		}
		void*& scratch = *reinterpret_cast<void**>(draw + 0x10);
		reinterpret_cast<GrowFn>(0x004589C0u)(draw, composite, model);
		const int* at = reinterpret_cast<const int*>(&unit->XPos__);
		for (UnitStruct* c = unit->FirstTransportedUnit_p; c; c = c->pNextUnitInSortBucket)
		{
			if (!shown(c))
				continue;
			reinterpret_cast<PictureFn>(0x004586A0u)(draw, c->Object3do, 1, -1);
			if (!c->Object3do->BodyImage)
				continue;
			const int* on = reinterpret_cast<const int*>(&c->XPos__);
			const int up = (on[1] - at[1]) >> 16;
			reinterpret_cast<MergeFn>(0x004B90A0u)(c->Object3do->BodyImage, scratch, (on[0] - at[0]) >> 16, ((on[2] - at[2]) >> 16) - (up >> 1), up);
		}
		reinterpret_cast<BlackFn>(0x004B96A0u)(scratch);
	}

	// In 0x45A470's place: ecx the draw, the composite on the stack, and the model in the caller's ebp.
	__declspec(naked) void ShadowOf()
	{
		__asm
		{
			push ebp
			push dword ptr [esp + 8]
			push ecx
			call Shadow
			ret 4
		}
	}

	int UG HealthBar(int id, int shown, char* why)
	{
		if (!s_callHooks[kBarSite])
			return Why(why, "the game's code for the health bars is not the stock one: none is hidden"), 0;
		s_noBar[(uint16_t)id] = !shown;
		return 1;
	}

	// The engine's order pass for one unit (0x48CD51), then the weapon ranges of the unit's finished
	// extensions when +showranges is on. An extension is never selected, so the engine's own pass
	// never reaches it; and for an aircraft the engine draws no range at all, since no order an
	// aircraft has asks for them (the descriptors' bit 0x10). The circle, its two colours that take
	// turns each tick and the label are the engine's (0x439419..0x4394C2); the label names the
	// extension, as two of them can carry the same weapon. Drawing only: nothing of the game changes.
	void __stdcall OrderPass(UnitStruct* unit, int mask, OFFSCREEN* ctx, void* view, int flag)
	{
		typedef void (__stdcall *PassFn)(UnitStruct*, int, OFFSCREEN*, void*, int);
		typedef void (__stdcall *CircleFn)(OFFSCREEN*, void*, void* centre, int radius, int colour, const char* label, int labelSlot);
		reinterpret_cast<PassFn>(VA_ORDER_PASS)(unit, mask, ctx, view, flag);
		const TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
		Unit* u = (mask & 0x10) && ta->Showranges && s_bays ? LuaOf(unit) : NULL;
		if (!u)
			return;
		const int colour = ta->desktopGUI.RadarObjecColor[(ta->GameTime & 1) ? 4 : 12];
		LuaDrones::Ranges(unit, u->host, ctx, view, colour);
		if (!(UgHostAsks(u->host) & UG_ASKS_HARD))
			return;
		int slot = 0;
		for (int h = 0, piece; (piece = UgHostHardpointPiece(u->host, h)) >= 0; h++)
		{
			UnitStruct* on = UgHostHolds(u->host, piece) == UG_HOLDS_EXTENSION ? ExtensionOn(unit, piece) : NULL;
			if (!on || Unfinished(on) || !on->UnitType)
				continue;
			for (int i = 0; i < 3; i++)
			{
				const WeaponStruct* weapon = WeaponAt(on, i);
				const int range = weapon ? (unsigned short)weapon->Range : 0;
				if (range < 2)                  // the engine's circle divides by zero at radius 1 (0x438EEE)
					continue;
				char label[80];
				_snprintf_s(label, _TRUNCATE, "%s: weapon%d range", on->UnitType->Name, i + 1);
				reinterpret_cast<CircleFn>(VA_RANGE_CIRCLE)(ctx, view, &on->XPos__, range, colour, label, slot++ % 3);
			}
		}
	}

	// A game tick of a unit this machine decides for, in the order the factory's own order has
	// in one tick (0x4027D9..0x402B3C): the next unit the player queued gets a hardpoint
	// (script:ChooseHardpoint, or the first free one that takes it) and is begun; then each build gets
	// the unit's whole build speed (the factory's (float)(WorkerTime / 30), 0x4029D5..0x402A09), or the
	// part of it the script set.
	void Bays(Unit* u, UnitStruct* unit)
	{
		const UnitDefStruct* def = unit->UnitType;
		const TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
		const int asks = UgHostAsks(u->host) & UG_ASKS_BUILD;
		if (!def || !ta || (!u->jobCount && !u->queueCount && !u->building && !u->switchedOn))
			return;
		const bool structure = (unit->UnitSelected & UnitStructure_State) != 0;
		Reap(u, unit);
		if (asks && u->queueCount)
		{   // a script that waits for its yard to open is asked again as soon as it says it stands ready
			const bool stance = CobInterpreter::Get(u->cob, 5, 0, 0, 0, 0) != 0;
			if (stance != u->stance)
				u->askAt = 0;
			u->stance = stance;
		}
		const bool paralysed = Paralysed(unit);
		while (!paralysed && u->queueCount && ta->GameTime - u->askAt >= 0)
		{
			const int type = u->queue[0].type;
			const UnitDefStruct* next = TypeAt(type);
			// What no hardpoint takes leaves the queue (the unit became this one with it), as a type
			// the game has no more does.
			const bool taken = next && UgHostTakes(u->host, next->UnitName) != 0;
			if (taken)
			{
				const int piece = UgHostHardpoint(u->host, next->UnitName);
				bool started = false;
				if (!UnitOf(u))
					return;
				const bool extension = UgHostHolds(u->host, piece) == UG_HOLDS_EXTENSION;
				// A building's unit begins in its yard, which the one before may not have left yet: the
				// plant's own order waits for that too (0x402899, 15 ticks a try).
				if (piece >= 0 && !OnPiece(unit, piece) && (!structure || extension || PadClear(unit, next, piece)))
				{
					char why[UG_WHY] = "";
					started = StartJob(u, unit, type, piece, true, why) != 0;
					if (!started && u->refused != type)
					{   // said once a type: it waits like a build with no bay
						u->refused = type;
						IDDrawSurface::OutptFmtTxt("[Units] %s: the hardpoint gets no %s: %s", def->UnitName, next->UnitName, why);
					}
				}
				if (!started)
				{
					u->askAt = ta->GameTime + (piece >= 0 ? kTryEvery : kAskEvery);
					break;
				}
			}
			if (!taken || --u->queue[0].count <= 0)
				memmove(u->queue, u->queue + 1, (size_t)(--u->queueCount) * sizeof u->queue[0]);
			if (!taken)
				Relabel(unit);
		}
		if (!BuildingBit(u, unit))
			return;
		for (int i = u->jobCount - 1; i >= 0; i--)
		{
			UnitStruct* frame = UnitAt(u->jobs[i].id);
			if (!frame || frame->TransporterUnit_p != unit || !Unfinished(frame))
				continue;
			// A step of nothing for a build that is paused: it tells the frame that it is being built
			// (event 0x8000, 0x41BA9D), without which the frame's own order takes it apart again
			// after a second (GetBuilt's decay, 0x402F5B..0x402F85).
			const float amount = u->jobs[i].paused || paralysed ? 0.0f : (float)(def->nWorkerTime / 30) * u->jobs[i].speed;
			if (reinterpret_cast<BuildStepFn>(VA_BUILD_STEP)(unit, frame, amount))
				Spray(unit, frame);
			if (!UnitOf(u))             // the script's own unit went in the step
				return;
		}
		Reap(u, unit);
		if (!BuildingBit(u, unit))
			return;
		// A building is on while it has something to build, as a plant under the factory's order is
		// (0x40278B..0x4027B3); a unit that moves is left as its player set it.
		const bool on = asks && structure && (u->jobCount || u->queueCount);
		if (on != u->switchedOn)
		{
			u->switchedOn = on;
			reinterpret_cast<StateBitsFn>(VA_STATE_BITS)(unit, STATE_ON, on);
		}
	}

	// The engine's finish is about to take a finished unit off its carrier (0x41B99A). A unit that
	// is being built on a piece of a Lua unit, by that unit or with another's help, stays on it
	// as an extension or a drone, or when the unit's script has UnitFinished, which lets it go with
	// Detach; else it is set down here, as a plant's is.
	int __stdcall FinishDetach(UnitStruct* built, UnitStruct* carrier, int piece, int how)
	{
		const Unit* u = built ? LuaOf(built->TransporterUnit_p) : NULL;
		if (u && JobAt(u, built->UnitInGameIndex) >= 0
			&& ((UgHostAsks(u->host) & UG_ASKS_DONE) || UgHostHolds(u->host, built->CarrierPiece) == UG_HOLDS_EXTENSION || LuaDrones::MotherOf((uint16_t)built->UnitInGameIndex)))
		{
			LuaDrones::Finished(built->TransporterUnit_p, built);
			return 0;
		}
		return reinterpret_cast<AttachFn>(VA_ATTACH)(built, carrier, piece, how);
	}

	// A finished extension on its host's hardpoint, which fights there (Extensions).
	bool OnHardpoint(const UnitStruct* unit)
	{
		const UnitStruct* carrier = unit->TransporterUnit_p;
		const Unit* u = carrier && !Unfinished(unit) && s_builtBy[(uint16_t)unit->UnitInGameIndex] == carrier->UnitInGameIndex ? LuaOf(carrier) : NULL;
		return u && UgHostHolds(u->host, unit->CarrierPiece) == UG_HOLDS_EXTENSION;
	}

	// Whether the finished unit shoots from the piece that carries it: an extension, and what is on a
	// hardpoint for passengers or drones that says fights.
	bool FightsAboard(const UnitStruct* unit)
	{
		if (OnHardpoint(unit))
			return true;
		const UnitStruct* carrier = unit->TransporterUnit_p;
		const Unit* u = carrier && !Unfinished(unit) && carrier->cOwnerID == unit->cOwnerID ? LuaOf(carrier) : NULL;
		return u && UgHostFights(u->host, unit->CarrierPiece) && UgHostHolds(u->host, unit->CarrierPiece) != UG_HOLDS_EXTENSION;
	}

	// The finished extensions of a unit this machine decides for, each tick, and what else fights
	// aboard it. The engine keeps a
	// carried unit from fighting by its BeCarried order alone, whose first step takes its weapon
	// slots from the weapon scan (0x4898B0 at 0x402FC0's state 0); the aim function runs for it all
	// the same (0x48ADDA). So an extension's slots go back to the scan (0x489800, which does
	// nothing to a slot that already is its), and it stands and fires as its host is told to: the
	// host's move and fire states are its own; a passenger goes by those its player gave it. On a
	// paralysed host the slots are taken from it again, with their targets, as the host's own are.
	void Extensions(UnitStruct* unit)
	{
		for (UnitStruct* c = NextCarried(unit, NULL); c; c = NextCarried(unit, c))
		{
			if (Unfinished(c))
				continue;
			const bool extension = OnHardpoint(c);
			if (s_builtBy[(uint16_t)c->UnitInGameIndex] == unit->UnitInGameIndex && !LuaDrones::MotherOf((uint16_t)c->UnitInGameIndex))
				Selectable(c, !extension);      // a drone is LuaDrones' own
			if (!FightsAboard(c))
				continue;
			const bool silent = Silent(c);
			reinterpret_cast<FreeSlotsFn>(silent ? VA_KEEP_SLOTS : VA_FREE_SLOTS)(c, 3);
			// 0x4898B0 leaves a slot an order of the unit's holds as it is, and on an air base it has orders (Silent).
			for (int i = 0; silent && i < UG_WEAPONS; i++)
			{
				const UnitWeaponSlot* s = SlotAt(c, i);
				if (s && (s->Flags & UWS_Present) && (s->Target || s->TargetSpot != 0x8000u))
					reinterpret_cast<ClearTargetFn>(VA_CLEAR_TARGET)(c, i);
			}
			if (extension)
				c->UnitSelected = (c->UnitSelected & ~(unsigned)UnitStanding_State) | (unit->UnitSelected & UnitStanding_State);
		}
	}

	int Running(const Unit* u, int type)
	{
		int n = 0;
		for (int i = 0; i < u->jobCount; i++)
		{
			const UnitStruct* frame = UnitAt(u->jobs[i].id);
			n += frame && TypeOf(frame->UnitType) == type;
		}
		return n;
	}

	// The build menu's click on a unit type, for the unit whose menu it is (0x41AC3C). A unit that has
	// a hardpoint to build the type on keeps what is queued here: the engine would give a unit that moves a
	// MOBILEBUILD order with no place, and its factory order ends at once for one (0x40277B).
	void __stdcall MenuQueue(const char* name, UnitStruct* unit, int amount)
	{
		Unit* u = LuaOf(unit);
		const TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
		const int type = u && name && UgHostTakes(u->host, name)
			? UnitName2ID(const_cast<char*>(name)) & 0xFFFF : 0;
		if (!type || !Mine(u))
		{
			reinterpret_cast<QueueFn>(VA_QUEUE)(name, unit, amount);
			return;
		}
		if (ta && unit->cOwnerID == (unsigned char)ta->LOS_Sight_PlayerID)
			PlaySound_Effect(const_cast<char*>(amount > 0 ? kAddBuild : kSubBuild), 0);
		if (amount > 0)
		{
			Unit::Queued* last = u->queueCount ? &u->queue[u->queueCount - 1] : NULL;
			if (last && last->type == type)
				last->count = last->count + amount > 9999 ? 9999 : last->count + amount;
			else if (u->queueCount < UG_JOBS)
			{
				u->queue[u->queueCount].type = (uint16_t)type;
				u->queue[u->queueCount++].count = amount;
			}
			u->askAt = 0;
		}
		else
		{   // from the end of the queue, then the newest build of the type, as the engine's own queue does (0x43B12C..0x43B1DC)
			int take = -amount;
			for (int i = u->queueCount - 1; i >= 0 && take > 0; i--)
			{
				if (u->queue[i].type != type)
					continue;
				const int n = u->queue[i].count < take ? u->queue[i].count : take;
				take -= n;
				if (!(u->queue[i].count -= n))
					memmove(u->queue + i, u->queue + i + 1, (size_t)(--u->queueCount - i) * sizeof u->queue[0]);
			}
			for (int i = u->jobCount - 1; i >= 0 && take > 0; i--)
			{
				const UnitStruct* frame = UnitAt(u->jobs[i].id);
				if (!frame || TypeOf(frame->UnitType) != type)
					continue;
				CancelJob(u, unit, i);
				take--;
				if (!LuaOf(unit))
					return;
			}
		}
		Relabel(unit);
	}

	// What a menu button shows queued of a type: with the engine's own count (0x439D80), what the
	// unit's script has in its queue and on its pieces.
	int __stdcall MenuCount(UnitStruct* unit, int type)
	{
		int n = reinterpret_cast<QueuedCountFn>(VA_QUEUED_COUNT)(unit, type);
		const Unit* u = type ? LuaOf(unit) : NULL;
		if (u)
		{
			for (int i = 0; i < u->queueCount; i++)
				n += u->queue[i].type == type ? u->queue[i].count : 0;
			n += Running(u, type);
		}
		return n;
	}

	// A builder of this machine's player other than `carrier` is selected: an order given now may be
	// to help with a build.
	bool BuilderSelected(const UnitStruct* carrier)
	{
		const TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
		int first, last;
		StretchOf(ta->Players[(unsigned char)ta->LocalHumanPlayer_PlayerID % 10], &first, &last);
		for (int id = first; id <= last; id++)
		{
			const UnitStruct* unit = &ta->BeginUnitsArray_p[id];
			if ((unit->UnitSelected & (UnitAlive_State | UnitSelected_State)) == (UnitAlive_State | UnitSelected_State) && unit != carrier
				&& unit->UnitType && (unit->UnitType->UnitTypeMask_0 & UNITINFOMASK_0::builder) && unit->Mover)
				return true;
		}
		return false;
	}

	// Whether what the mouse does now may be an order: always with orders on the left button. With
	// them on the right one (Interface Type 1) and none chosen in the menu, that button's press alone:
	// the left one selects then.
	bool MayOrder()
	{
		const TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
		return ta->InterfaceType != 1 || ta->PrepareOrder_Type != ordertype::STOP || ta->MouseMessage == WM_RBUTTONDOWN;
	}

	// The unit under the pointer, for the engine (0x499278). A unit that stands on the piece it was
	// built on gives way to the unit that carries it: a click selects the carrier, whose build
	// menu the player wants, and an order given with the pointer there is about the carrier. But a
	// unit still under construction is itself while a builder that moves is selected: the order is
	// then to help build it, as with a frame in a plant's yard. So is a targetable extension that is
	// hurt, which a builder can repair; and to another player, who may shoot at it, any targetable one.
	unsigned short __stdcall UnderPointer()
	{
		const unsigned short found = (unsigned short)FindMouseUnit();
		const UnitStruct* unit = found ? UnitAt(found) : NULL;
		const UnitStruct* carrier = unit ? unit->TransporterUnit_p : NULL;
		if (!carrier || !s_builtBy[found] || s_builtBy[found] != (uint16_t)carrier->UnitInGameIndex)
			return found;
		const bool targetable = LuaUnits::Extension(unit) == LuaUnits::EXTENSION_TARGETABLE;
		if (targetable && unit->cOwnerID != (*TAmainStruct_PtrPtr)->LocalHumanPlayer_PlayerID)
			return found;
		const bool work = Unfinished(unit) || (targetable && unit->Health < (int)unit->UnitType->nMaxHP);
		return work && MayOrder() && BuilderSelected(carrier) ? found : (unsigned short)carrier->UnitInGameIndex;
	}

	// Every unit under construction on a Lua unit's piece is known as built by it, on every machine.
	void Record(const UnitStruct* unit)
	{
		int n = 0;
		for (const UnitStruct* c = NextCarried(unit, NULL); c && n < UG_UNIT_IDS; c = NextCarried(unit, c), n++)
		{
			if (Unfinished(c))
				s_builtBy[(uint16_t)c->UnitInGameIndex] = (uint16_t)unit->UnitInGameIndex;
		}
	}

	// The engine's loop over a unit's three slots, where a slot has passed every test and is about
	// to be fired (0x49E419, `mov edx,1`): edi the unit, esi the slot's last byte.
	int __stdcall FireRouter(PInlineX86StackBuffer regs)
	{
		UnitStruct* unit = reinterpret_cast<UnitStruct*>(regs->Edi);
		UnitWeaponSlot* s = reinterpret_cast<UnitWeaponSlot*>(regs->Esi - offsetof(UnitWeaponSlot, Flags));
		if (LuaUnits::MayFire(unit, s, (s->Flags & UWS_IndexMask) >> 2))
			return 0;
		regs->rtnAddr_Pvoid = reinterpret_cast<LPVOID>(VA_NEXT_SLOT);
		return X86STRACKBUFFERCHANGE;
	}

	// The engine's target setter (0x48A060, stdcall: the unit, the target, the slot's number), at
	// its entry, where ExtraWeapons.cpp does not stand.
	int __stdcall TargetRouter(PInlineX86StackBuffer regs)
	{
		UnitStruct** args = reinterpret_cast<UnitStruct**>(regs->Esp + 4);
		UnitStruct* wanted = LuaUnits::Target(args[0], args[1], (int)reinterpret_cast<DWORD>(args[2]));
		if (wanted)
		{
			args[1] = wanted;
			return 0;
		}
		regs->rtnAddr_Pvoid = reinterpret_cast<LPVOID>(VA_SET_TARGET_END);     // its `ret 0xC`: nothing is set
		return X86STRACKBUFFERCHANGE;
	}

	UgGame GAME = { Log, Read, Release, IsUnitsOwn, GameTime, Random, HasPiece, Turn, Move, Spin, StopSpin, SetFlag, Angle, Offset, Turning,
	                Moving, Rest, Step, PiecePosition, Explode, Emit, GetValue, SetValue, Answer, Armed, About, Carrier, Carried, Attach, Drop,
	                {}, Mine, Player, Place, Order, Other, GetOf, WaterLevel, Aboard, OnPieceOf, PlayerOf, Passes, Units, Tell, Send,
	                WeaponName, WeaponTarget, WeaponReload, WeaponCanHit, WeaponPrefer, WeaponClear,
	                Jobs, Built, Build, JobDoes, Queued, SetDown, RemoveBuilt, Layer, Limit, Moves, Become, GiveForm, Change, Became, Begun, HealthBar,
	                Task, MotherOf, LayerOfOther, OrderOfUnit, Reserved };

	// The engine asks nothing of a unit before its Create but when a saved game made it; then Create
	// comes first, so a script always starts there.
	void Begin(Unit* u, const char* name)
	{
		if (u->created)
			return;
		u->created = true;
		if (!name || _stricmp(name, "Create"))
			UgHostCall(u->host, "Create", 0, NULL, 0, 1);
	}

	void Say(const char* format, ...)
	{
		char line[64];                      // the chat keeps 63 characters a line
		va_list args;
		va_start(args, format);
		_vsnprintf_s(line, _TRUNCATE, format, args);
		va_end(args);
		SendText(line, 0);
	}

	// What the game is: gameingstate::MENU where it is not known.
	unsigned GameType()
	{
		const TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
		const GameingState* game = ta ? ta->GameingState_Ptr : NULL;
		return game ? game->State : (unsigned)gameingstate::MENU;
	}

	// Puts a router at a site whose bytes are the stock ones; else logs `missing`, which has the site's address in it.
	template <size_t N>
	void HookOne(std::unique_ptr<InlineSingleHook>& hook, DWORD at, const BYTE (&bytes)[N], InlineX86HookRouter router, const char* missing)
	{
		if (!memcmp(reinterpret_cast<const void*>(at), bytes, N))
			hook.reset(new InlineSingleHook(at, N, INLINE_5BYTESLAGGERJMP, router));
		else
			IDDrawSurface::OutptFmtTxt(missing, at);
	}

	// Whether all the sites of a table hold the stock bytes; the first that does not is logged.
	template <typename Site, size_t N>
	bool AllStock(const Site (&sites)[N], const char* missing)
	{
		for (const Site& site : sites)
			if (memcmp(reinterpret_cast<const void*>(site.at), site.bytes, site.size))
			{
				IDDrawSurface::OutptFmtTxt(missing, site.at);
				return false;
			}
		return true;
	}
	template <typename Site, size_t N>
	void HookAll(std::unique_ptr<InlineSingleHook> (&hooks)[N], const Site (&sites)[N])
	{
		for (size_t i = 0; i < N; i++)
			hooks[i].reset(new InlineSingleHook(sites[i].at, sites[i].size, INLINE_5BYTESLAGGERJMP, sites[i].router));
	}

	// The mover's hooks stand where every unit that moves passes each tick, so they wait for the
	// first limit a script sets, or the first script with Steer: a game without pays nothing for them.
	const char* const kNoMover = "[Units] the engine's mover at 0x%X is not the stock one: a script sets no speed, turn or "
		"altitude limit, and script:Steer is not asked";
	bool HookMover()
	{
		if (s_moves && !s_moveHooks[0])
		{
			s_moves = AllStock(kMoveSites, kNoMover);   // again: another patch may have come since
			if (s_moves)
				HookAll(s_moveHooks, kMoveSites);
		}
		return s_moves;
	}
	void HookSteer(int kind)
	{
		if (UgHostKindAsks(kind) & UG_ASKS_STEER)
			HookMover();
	}
}

bool LuaUnits::Changed(const void* create)
{
	const BYTE* b = static_cast<const BYTE*>(create);
	uint16_t type, id;
	memcpy(&type, b + 1, 2);
	memcpy(&id, b + 3, 2);
	const UnitDefStruct* def = TypeAt(type);
	UnitStruct* unit = def ? UnitAt(id) : NULL;
	Unit* u = unit ? LuaOf(unit) : NULL;
	const double seconds = u && unit->UnitType && (unit->UnitSelected & UnitAlive_State) ? UgHostFormSeconds(u->host, def->UnitName) : -1;
	return seconds >= 0 && !Mine(u) && ChangeType(u, unit, type, (int)(seconds * 30 + 0.5));
}

bool LuaUnits::Enabled()
{
	const unsigned type = GameType();
	return type == gameingstate::SKIRMISH || type == gameingstate::CAMPAIGN || type == gameingstate::MULTI;
}

bool LuaUnits::Networked() { return GameType() == gameingstate::MULTI; }

namespace
{
	// The level reads each unit type's file and then its script, one type after the other by name
	// (0x42D6C2..0x42D917): a Lua file run there would find nothing in Game.UnitInfo of the types after
	// its own. So the files are run past the loop, at the call that follows it.
	const DWORD VA_TYPES_READ = 0x0042D926u, VA_TYPES_READ_CALL = 0x004D8710u;
	typedef int (__cdecl *TypesReadFn)(void* types);
	std::unique_ptr<SingleHook> s_typesHook;
	BYTE s_typesRel[4];
	int __cdecl TypesRead(void* types)
	{
		while (const int kind = UgHostKindWaits(1))
			LuaUnits::KindRuns(kind);
		return reinterpret_cast<TypesReadFn>(VA_TYPES_READ_CALL)(types);
	}
}

void LuaUnits::Install()
{
	if (StockCode::CallsTo(VA_TYPES_READ, VA_TYPES_READ_CALL))
		StockCode::Redirect(s_typesHook, s_typesRel, VA_TYPES_READ, TypesRead);
	else
		IDDrawSurface::OutptFmtTxt("[Units] the engine's call at 0x%X is not the stock one: a type's Lua file is run as the first unit of it is made", VA_TYPES_READ);
	PacketChatRouter::GetInstance()->RegisterHandler(ChatHijackId::LuaUnitMessage, Receive, /*fireInDemo=*/true, /*fireForWatchers=*/true);
	HookOne(s_checkHook, VA_CHECK_STORE, kCheckStore, CheckValue, "[Units] the engine's unit check at 0x%X is not the stock one: a Lua script is not "
		"part of it, and players whose Lua files differ are not told apart");
	// A script's say over its unit's weapons. ExtraWeapons.cpp, installed before this, stands at the
	// target setter and has its own loop for a unit with more than three weapons: it asks from there.
	HookOne(s_fireHook, VA_FIRE_READY, kFireReady, FireRouter, "[Units] the engine's weapon loop at 0x%X is not the stock one: a script's CanFire is "
		"not asked for a unit's first three weapons");
	// Building on a unit's pieces. All of the calls the builds need or none: without the first a
	// finished unit would drop off its piece, and the menu's queue is of no use without the builds.
	DWORD at[_countof(kCallSites)];     // 0: not stock
	bool all = true;
	for (int i = 0; i < kCallSiteCount; i++)
	{
		const CallSite& site = kCallSites[i];
		at[i] = StockCode::CallsTo(site.at, site.to) ? site.at : site.orAt && StockCode::CallsTo(site.orAt, site.to) ? site.orAt : 0;
		if (!at[i])
			IDDrawSurface::OutptFmtTxt("[Units] the engine's call at 0x%X is not the stock one: %s", site.at,
				i < kNeeded ? "nothing is built on a unit's pieces (self:Build, script.hardpoints)" : site.what);
		all = all && (at[i] || i >= kNeeded);
	}
	for (int i = 0; i < kCallSiteCount; i++)
		if (at[i] && (all || i >= kNeeded))
			StockCode::Redirect(s_callHooks[i], s_callRel[i], at[i], kCallSites[i].ours);
	s_bays = all;
	memset(s_builtBy, 0, sizeof s_builtBy);
	memset(s_noBar, 0, sizeof s_noBar);
	memset(s_lua, 0, sizeof s_lua);
	if (all)
	{
		LuaExtensions::Install();
		LuaDrones::Install();
	}
	// How a unit moves. All of the mover's sites or none: a limit that held a unit's speed and not
	// the braking that goes with it would be worse than none.
	s_moves = AllStock(kMoveSites, kNoMover);
	HookOne(s_landHook, VA_LAND_HEIGHT, kLandHeight, LandHeightRouter, "[Units] the engine's landing at 0x%X is not the stock one: an aircraft that "
		"floats comes down to the sea bed before it is put on the water");
	if (all)
	{
		HookOne(s_assistHook, VA_ASSIST, kAssist, AssistRouter, "[Units] the engine's guard at 0x%X is not the stock one: a builder that guards a "
			"unit does not help with what it builds on its pieces");
		HookOne(s_airAssistHook, VA_AIR_ASSIST, kAirAssist, AirAssistRouter, "[Units] the engine's guard at 0x%X is not the stock one: a construction "
			"aircraft that guards a unit does not help with what it builds on its pieces");
		// All of them or none: a button that is lit for an order the unit refuses is what this ends.
		if (AllStock(kAttackSites, "[Units] the engine's code at 0x%X is not the stock one: a unit with hardpoints and no gun on them is still offered an attack"))
			HookAll(s_attackHooks, kAttackSites);
	}
	if (MoreWeapons())
		return;
	HookOne(s_targetHook, VA_SET_TARGET, kSetTarget, TargetRouter, "[Units] the engine's target setter at 0x%X is not the stock one: a script's "
		"ChooseTarget is not asked, and weapon:SetTarget holds no target");
}

void LuaUnits::Uninstall()
{
	LuaExtensions::Uninstall();
	LuaDrones::Uninstall();
	s_checkHook.reset();
	s_typesHook.reset();
	s_fireHook.reset();
	s_targetHook.reset();
	for (int i = 0; i < kCallSiteCount; i++)
		s_callHooks[i].reset();
	for (auto& hook : s_moveHooks)
		hook.reset();
	s_assistHook.reset();
	s_airAssistHook.reset();
	s_landHook.reset();
	for (auto& hook : s_attackHooks)
		hook.reset();
	s_moves = false;
	s_bays = false;
}

// In a network game, and in the recording of one, from the archives only: the engine's unit check
// has compared those between the players (CheckValue above), and a loose file is one player's own.
void* LuaUnits::ReadScript(const char* path, unsigned* size)
{
	return Networked() ? LuaFacts::ReadArchived(path, size) : CobInterpreter::ReadFile(path, size);
}

int LuaUnits::LoadKind(const char* cobPath, const void* blob, uint32_t pieces, bool relocated)
{
	const char* slash = strrchr(cobPath, '\\');
	const char* file = slash ? slash + 1 : cobPath;
	const char* dot = strrchr(file, '.');
	const size_t folder = (size_t)(file - cobPath), length = dot ? (size_t)(dot - file) : strlen(file);
	char name[32];
	// Only a game whose units can run a Lua script reads one: a file's own lines run as it is loaded.
	// The game's type is set (0x434AB0(type): 2 pushed at 0x4273ED and 0x430B8B, 1 at 0x42753B and
	// 0x427563, 3 at 0x427125, a saved game's own at 0x49268F) before its level loads: measured for
	// a skirmish, a network game and a saved skirmish (docs/engine-map/cob.md), not for a campaign.
	if (!Enabled())
		return 0;
	if (!length || length >= sizeof name || folder >= sizeof s_folder || pieces > CobVm::kMostPieces)
		return 0;
	memcpy(name, file, length);
	name[length] = 0;
	memcpy(s_folder, cobPath, folder);
	s_folder[folder] = 0;

	// Most types have no Lua file: the host is not started to find that out.
	if (!UgHostStarted())
	{
		char lua[sizeof s_folder + sizeof name + 4];
		unsigned size = 0;
		_snprintf_s(lua, _TRUNCATE, "%s%s.lua", s_folder, name);
		void* found = ReadScript(lua, &size);
		if (!found)
			return 0;
		CobInterpreter::FreeFile(found);
	}

	// The pieces' names, where the .cob has them: offsets in the file as it is read, pointers once
	// the engine's load has relocated them (0x4B24E4). CobVm's Loadable() has proven each a whole
	// text in the file.
	const char** names = new (std::nothrow) const char*[pieces + 1];
	if (!names)
		return 0;
	const unsigned char* b = static_cast<const unsigned char*>(blob);
	const CobHeader* h = static_cast<const CobHeader*>(blob);
	const uint32_t* table = relocated ? reinterpret_cast<const uint32_t*>(h->PieceNameOffsets)
	                                  : reinterpret_cast<const uint32_t*>(b + (uint32_t)(uintptr_t)h->PieceNameOffsets);
	for (uint32_t i = 0; i < pieces; i++)
		names[i] = relocated ? reinterpret_cast<const char*>(table[i]) : reinterpret_cast<const char*>(b + table[i]);

	GAME.facts = *LuaFacts::Facts();
	if (!UgHostStarted() && !UgHostStart(&GAME))
	{
		delete[] names;
		IDDrawSurface::OutptFmtTxt("[Units] no memory for the Lua host; every unit runs its COB script");
		return 0;
	}
	if (!s_kinds)
		memset(s_partial, 0, sizeof s_partial);     // a player's id is another in each network game
	const int kind = UgHostLoadKind(name, names, (int)pieces);
	delete[] names;
	if (kind)
		s_kinds++;
	else if (!s_kinds)
		UgHostStop();
	return kind;
}

bool LuaUnits::ReloadKind(int kind)
{
	const bool good = UgHostReloadKind(kind) != 0;
	HookSteer(kind);
	return good;
}

// Runs the kind's file if that is still to be done: at the end of the level's load of its unit types,
// or where a type is asked for before or without that.
bool LuaUnits::KindRuns(int kind)
{
	if (kind < 1 || UgHostKindWaits(kind) != kind)
		return UgHostKindRuns(kind) != 0;
	const bool runs = UgHostRunKind(kind) != 0;
	HookSteer(kind);
	IDDrawSurface::OutptFmtTxt("[Units] %s%s.lua %s", s_folder, UgHostKindName(kind),
		runs ? "loaded: the type's units run it" : "failed: the type's units run its COB script");
	return runs;
}

void LuaUnits::HoldKind(int kind) { UgHostHoldKind(kind); }

void LuaUnits::DropKind(int kind)
{
	if (!UgHostStarted() || !UgHostKindName(kind))
		return;
	if (UgHostDropKind(kind) && !--s_kinds)
		UgHostStop();                       // the next game starts with nothing of this one
}

LuaUnits::Unit* LuaUnits::Create(int kind, unsigned char* cob, uint32_t pieces)
{
	if (!Enabled() || !KindRuns(kind))
		return NULL;
	Unit* u = new (std::nothrow) Unit();
	if (!u)
		return NULL;
	u->cob = cob;
	u->pieces = pieces;
	const UnitStruct* unit = UnitOf(u);
	u->host = UgHostCreate(kind, u, unit ? unit->UnitInGameIndex : 0);
	if (!u->host)
	{
		delete u;
		return NULL;
	}
	u->speedLimit = u->turnLimit = -1.0f;
	u->altitude = -1;
	if (unit)
		s_lua[(uint16_t)unit->UnitInGameIndex] = 1;
	return u;
}

void LuaUnits::Destroy(Unit* u)
{
	const UnitStruct* unit = UnitOf(u);
	if (const int id = unit ? (uint16_t)unit->UnitInGameIndex : 0)
	{
		s_lua[id] = 0;
		LuaDrones::MotherGone(id, u->host, (unit->UnitSelected & UnitDying_State) || unit->Health <= 0);
		if (u->built)                       // no one's any more: the number goes to another unit
			PassBuilt(id, 0);
	}
	UgHostDestroy(u->host);
	Unhold(u);
	delete u;
}

void LuaUnits::Gone(const UnitStruct* unit)
{
	const int id = unit ? (uint16_t)unit->UnitInGameIndex : 0;
	if (!id)
		return;
	s_builtBy[id] = 0;
	s_noBar[id] = 0;
	LuaExtensions::Host(unit, false);
	// The engine gives the number to the next unit made (0x486036): no weapon may know that one by it.
	const TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
	for (unsigned i = 1; i < UG_UNIT_IDS && i < ta->UnitArraySlots; i++)
		if (Unit* u = s_lua[i] ? LuaOf(&ta->BeginUnitsArray_p[i]) : NULL)
			for (int k = 0; k < UG_WEAPONS; k++)
			{
				if (u->prefer[k] == id)
					u->prefer[k] = 0;
				if (u->chosen[k] == id || u->offered[k] == id)
					u->chosen[k] = u->offered[k] = 0;
			}
}

void LuaUnits::Restart(Unit* u)
{
	Rest(u);
	u->created = false;
	Begin(u, NULL);
}

int LuaUnits::Start(Unit* u, const char* name, int argc, const int32_t* args, uint32_t callback, int now)
{
	Begin(u, name);
	return UgHostCall(u->host, name, argc, reinterpret_cast<const int*>(args), callback, now);
}

int LuaUnits::Query(Unit* u, const char* name, int32_t io[4])
{
	Begin(u, name);
	return UgHostQuery(u->host, name, reinterpret_cast<int*>(io));
}

UgUnit* LuaUnits::HostOf(const UnitStruct* unit)
{
	const Unit* u = LuaOf(unit);
	return u ? u->host : NULL;
}
int LuaUnits::BuiltBy(int unit) { return s_builtBy[(uint16_t)unit]; }
int LuaUnits::SetDown(UnitStruct* unit, int other, const double* xz, char* why)
{
	Unit* u = LuaOf(unit);
	return u ? ::SetDown(u, other, xz, why) : 0;
}
void LuaUnits::Spray(UnitStruct* unit, const UnitStruct* on) { ::Spray(unit, on); }
int LuaUnits::Step(const UnitStruct* unit, int axis)
{
	const Unit* u = LuaOf(unit);
	return u ? u->moved[axis] : 0;
}

void LuaUnits::Tick(Unit* u)
{
	if (!u->ticked)
	{
		u->ticked = true;
		for (size_t i = 0; i < s_held.size(); )
		{
			if (s_held[i].unit != u)
			{
				i++;
				continue;
			}
			const std::vector<unsigned char> bytes = std::move(s_held[i].bytes);
			s_held.erase(s_held.begin() + i);
			Send(u, bytes.data(), (int)bytes.size());
		}
	}
	if (const UnitStruct* unit = UnitOf(u))
	{   // how far the unit came in the tick: its velocity, for a script that asks
		int now[3];
		PlaceOf(unit, now);
		for (int i = 0; i < 3; i++)
		{
			u->moved[i] = u->placed ? now[i] - u->at[i] : 0;
			u->at[i] = now[i];
		}
		u->placed = true;
	}
	if (UnitStruct* unit = UnitOf(u))
		Hold(u, unit);
	if (UnitStruct* unit = UnitOf(u))
	{
		if (unit->FirstTransportedUnit_p)
		{
			Record(unit);
			u->built = true;
		}
	}
	Begin(u, NULL);
	UgHostTick(u->host);
	if (const UnitStruct* unit = UnitOf(u))
		LuaExtensions::Host(unit, unit->FirstTransportedUnit_p && UgHostHardpointPiece(u->host, 0) >= 0);
	// After the script's turn, as the engine's orders run after the scripts in a tick: a build
	// begun here, and what it starts in the script, are a tick apart as a plant's are.
	if (UnitStruct* unit = UnitOf(u))
	{
		if (s_bays && Mine(u))
		{
			if (u->built)                       // also without hardpoints: a reload or Become can have taken them away
				Extensions(unit);
			Bays(u, unit);
			if (!(unit = UnitOf(u)))
				return;
			if (!Unfinished(unit) && LuaDrones::Has((uint16_t)unit->UnitInGameIndex))
			{
				HookMover();                    // a drone that docks comes to the height of its piece there
				LuaDrones::Tick(unit, u->host);
				if (!(unit = UnitOf(u)))
					return;
			}
			if ((unit->UnitSelected & UnitSelected_State) && Unarmed(unit) != u->unarmed)
			{
				u->unarmed = !u->unarmed;
				UpdateSelectUnitEffect();       // the engine reads the buttons' state when the selection changes: again now
			}
		}
		else
			u->jobCount = u->queueCount = 0;     // another machine decides for it now
		if (u->after)
		{   // The unit it took the place of has left the map. That one, and what it carried, held the
			// squares when this one was made, and the engine's placement files nothing for a unit that
			// stays on its square (0x48AA35..0x48AA68): its own squares are filed here.
			const UnitStruct* old = UnitAt(u->after);
			if (!old || !LuaOf(old) || !LuaOf(old)->leaving)
			{
				u->after = 0;
				if (!unit->TransporterUnit_p)
					Refile(unit);
			}
		}
		if (u->changeTo)
		{   // before the moves the script asked for, which are then the new form's
			ChangeType(u, unit, u->changeTo, u->changeTicks);
			u->changeTo = 0;
		}
		if (u->moving && !Paralysed(unit))
			Perform(u, unit);
		if (Mine(u))
			CallIn(u, unit);
		if (u->leaving)
			Leave(unit);
	}
}

int LuaUnits::Extension(const UnitStruct* unit)
{
	const UnitStruct* host = unit->TransporterUnit_p;
	const Unit* u = host && s_builtBy[(uint16_t)unit->UnitInGameIndex] == (uint16_t)host->UnitInGameIndex ? LuaOf(host) : NULL;
	const int holds = u ? UgHostHolds(u->host, unit->CarrierPiece) : UG_HOLDS_NOTHING;
	if (holds != UG_HOLDS_EXTENSION && holds != UG_HOLDS_DRONE)
		return 0;
	return UgHostTargetable(u->host, unit->CarrierPiece, unit->UnitInGameIndex) ? EXTENSION_TARGETABLE : EXTENSION_PART;
}

int LuaUnits::AimsAt(UnitStruct* unit, const WeaponStruct* weapon)
{
	for (int i = 0; i < UG_WEAPONS; i++)
	{
		const UnitWeaponSlot* s = WeaponAt(unit, i) == weapon ? SlotAt(unit, i) : NULL;
		if (s && s->Target)
			return (uint16_t)s->Target;
	}
	return 0;
}

bool LuaUnits::MayFire(UnitStruct* unit, UnitWeaponSlot* slot, int index)
{
	Unit* u = LuaOf(unit);
	if (!u || !slot || !(UgHostAsks(u->host) & UG_ASKS_FIRE))
		return true;
	const PlayerStruct* owner = OwnerOf(unit);
	if (!owner || !Decides(*owner))             // another machine's unit: its owner's machine held the shot or did not
		return true;
	// A turret's fire function, and a vertical launcher's, fire nothing before the aim script has
	// answered (0x49D596, 0x49DD33's test of the slot's +8): the script is asked once it has.
	const WeaponStruct* w = slot->Weapon;
	if (w && (w->WeaponTypeMask & (WTM_Turret | WTM_VLaunch)) && !slot->AimComplete)
		return true;
	return UgHostCanFire(u->host, index + 1) != 0;
}

UnitStruct* LuaUnits::Target(UnitStruct* unit, UnitStruct* target, int index)
{
	if (s_setting || !unit || !target || index < 0 || index >= UG_WEAPONS)
		return target;
	if (unit->TransporterUnit_p && Paralysed(unit->TransporterUnit_p) && FightsAboard(unit))
		return NULL;                        // nor does an order of its own give it one before Extensions looks again
	Unit* u = LuaOf(unit);
	const PlayerStruct* owner = u ? OwnerOf(unit) : NULL;
	if (!owner || !Decides(*owner))             // another machine's unit: its owner's machine chose
		return target;
	const TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
	const int offer = target->UnitInGameIndex, now = ta->GameTime;
	if (u->prefer[index])
	{
		if (UnitStruct* held = Hittable(unit, u->prefer[index], index))
			return held;
		u->prefer[index] = 0;
	}
	if (u->spot[index].set)
	{   // nothing is set over the script's point
		int at[3];
		if (SpotHittable(unit, u->spot[index], index, at))
			return NULL;
		u->spot[index].set = false;
	}
	if (!(UgHostAsks(u->host) & UG_ASKS_TARGET))
		return target;
	if (u->chosen[index] && u->offered[index] == offer)
	{   // the same offer again: the same answer, while it holds
		if (UnitStruct* held = Hittable(unit, u->chosen[index], index))
			return held;
		u->chosen[index] = 0;
	}
	if (u->quiet[index] && now - u->quiet[index] < 0)
		return NULL;
	int ids[UG_TARGETS];
	// Within the weapon's range and a little more, as the engine's own finder looks (0x40B7B0 asks
	// 0x40AD80 for the range 0x49ADF0 gives): what the weapon can hit of those is Hittable's to say.
	const WeaponStruct* weapon = WeaponAt(unit, index);
	const int count = Seen(unit, weapon ? (unsigned short)weapon->Range + 128 : -1, index, offer, ids, UG_TARGETS);
	const int answer = UgHostChoose(u->host, index + 1, ids, count);
	u->offered[index] = offer;
	u->chosen[index] = answer < 0 ? offer : answer;     // the game's own choice stands: for this offer, not asked again
	u->quiet[index] = 0;
	if (answer < 0)
		return target;
	if (!answer)
	{   // none: the weapon has no target, and the game offers its next
		u->quiet[index] = now + kQuietTicks;
		Untarget(unit, index);
		return NULL;
	}
	UnitStruct* taken = UnitAt(answer);
	return taken ? taken : target;
}

// A saved game keeps two blocks after the unit's table, each only when there is something in it,
// between two marks and with its size before the second. First how the script moves the unit:
//   its limits (speed, turn, altitude), the place of its own order in the unit's list, the move it
//   asked for that is still to be done, and that one's point
// Then, at the very end of the bytes, what the unit builds on its pieces:
//   the builds: a count, then each one's unit number, its speed and whether it is paused
//   the queue: a count, then each type's name (32 bytes) and how many
//   the units known as built by it: a count, then each one's number
namespace
{
	const uint32_t kBaysMark = 0x5941424Cu;     // "LBAY"
	const uint32_t kMovesMark = 0x564F4D4Cu;    // "LMOV": the limits and the orders of a script's own, before the builds' block
	const uint32_t kMovesBlock = 44;
	const uint32_t kDronesMark = 0x4E52444Cu;   // "LDRN": what its drones are doing (LuaDrones::Keep), before that one
	std::vector<unsigned char> s_kept;
	void Put(const void* from, size_t n) { s_kept.insert(s_kept.end(), static_cast<const unsigned char*>(from), static_cast<const unsigned char*>(from) + n); }
	void Put32(uint32_t v) { Put(&v, 4); }
	struct Reader
	{
		const unsigned char* at; const unsigned char* end; bool bad;
		void Take(void* to, size_t n) { if ((size_t)(end - at) < n) { bad = true; memset(to, 0, n); return; } memcpy(to, at, n); at += n; }
		uint32_t Take32() { uint32_t v; Take(&v, 4); return v; }
	};
}

const void* LuaUnits::Keep(Unit* u, size_t* size)
{
	const void* table = UgHostKeep(u->host, size);
	const UnitStruct* unit = UnitOf(u);
	const int id = unit ? (uint16_t)unit->UnitInGameIndex : 0;
	uint32_t builtCount = 0;
	for (int i = 1; u->built && id && i < UG_UNIT_IDS; i++)
		builtCount += s_builtBy[i] == id;
	const bool bays = u->jobCount || u->queueCount || builtCount, limits = u->speedLimit >= 0 || u->turnLimit >= 0 || u->altitude >= 0;
	const int went = unit ? PlaceOfWent(u, const_cast<UnitStruct*>(unit)) : 0;
	const bool moves = limits || went || u->moving, drones = id && LuaDrones::Has(id);
	if (!bays && !moves && !drones)
		return table;
	s_kept.clear();
	if (table)
		Put(table, *size);
	if (drones)
	{
		const size_t start = s_kept.size();
		Put32(kDronesMark);
		LuaDrones::Keep(id, s_kept);
		Put32((uint32_t)(s_kept.size() - start + 8));
		Put32(kDronesMark);
	}
	if (moves)
	{
		Put32(kMovesMark);
		Put(&u->speedLimit, 4);
		Put(&u->turnLimit, 4);
		Put32((uint32_t)u->altitude);
		Put32((uint32_t)went);
		Put32((uint32_t)u->moving);
		Put(u->goTo, sizeof u->goTo);
		Put32(kMovesBlock);
		Put32(kMovesMark);
	}
	*size = s_kept.size();
	if (!bays)
		return s_kept.data();
	const size_t start = s_kept.size();
	Put32(kBaysMark);
	Put32((uint32_t)u->jobCount);
	for (int i = 0; i < u->jobCount; i++)
	{
		Put32(u->jobs[i].id);
		Put(&u->jobs[i].speed, 4);
		Put32(u->jobs[i].paused);
	}
	Put32((uint32_t)u->queueCount);
	for (int i = 0; i < u->queueCount; i++)
	{
		char name[32] = "";
		if (const UnitDefStruct* def = TypeAt(u->queue[i].type))
			strncpy_s(name, def->UnitName, _TRUNCATE);
		Put(name, sizeof name);
		Put32((uint32_t)u->queue[i].count);
	}
	Put32(builtCount);
	for (int i = 1; builtCount && i < UG_UNIT_IDS; i++)
		if (s_builtBy[i] == id)
			Put32((uint32_t)i);
	Put32((uint32_t)(s_kept.size() - start + 8));
	Put32(kBaysMark);
	*size = s_kept.size();
	return s_kept.data();
}

// The unit of its player that keeps what the player's units share: the lowest-numbered with a script,
// COB or Lua.
const void* LuaUnits::KeepShared(const UnitStruct* unit, size_t* size)
{
	const TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
	if (!UgHostStarted() || !unit || unit->cOwnerID >= 10)
		return NULL;
	int first, last;
	StretchOf(ta->Players[unit->cOwnerID], &first, &last);
	for (int id = first; id <= last; id++)
	{
		const UnitStruct* each = &ta->BeginUnitsArray_p[id];
		if (each == unit)
			break;
		if (each->cOwnerID == unit->cOwnerID && (each->UnitSelected & UnitAlive_State) && each->UnkPTR2)
			return NULL;
	}
	return UgHostKeepShared(unit->cOwnerID, size);
}

void LuaUnits::RestoreShared(const UnitStruct* unit, const void* bytes, size_t size)
{
	if (UgHostStarted() && unit)
		UgHostRestoreShared(unit->cOwnerID, bytes, size);
}

void LuaUnits::Restore(Unit* u, const void* bytes, size_t size)
{
	const unsigned char* all = static_cast<const unsigned char*>(bytes);
	uint32_t block = 0, mark = 0;
	if (all && size >= 16)
	{
		memcpy(&block, all + size - 8, 4);
		memcpy(&mark, all + size - 4, 4);
	}
	if (mark == kBaysMark && block >= 16 && block <= size && !memcmp(all + size - block, &kBaysMark, 4))
	{
		Reader r = { all + size - block + 4, all + size - 8, false };
		const UnitStruct* unit = UnitOf(u);
		Unit::Job jobs[UG_JOBS];
		Unit::Queued queue[UG_JOBS];
		uint32_t jobCount = r.Take32(), queueCount = 0, builtCount = 0;
		for (uint32_t i = 0; i < jobCount && !r.bad; i++)
		{
			const uint32_t id = r.Take32();
			float speed;
			r.Take(&speed, 4);
			const bool paused = r.Take32() != 0;
			if (i < UG_JOBS)
			{
				jobs[i].id = (uint16_t)id;
				jobs[i].speed = speed >= 0 && speed <= 1 ? speed : 1.0f;
				jobs[i].paused = paused;
			}
		}
		queueCount = r.Take32();
		for (uint32_t i = 0; i < queueCount && !r.bad; i++)
		{
			char name[33] = "";
			r.Take(name, 32);
			const int count = (int)r.Take32();
			if (i < UG_JOBS)
			{
				queue[i].type = (uint16_t)TypeOf(LuaFacts::Type(name));
				queue[i].count = count > 0 && count <= 9999 ? count : 0;
			}
		}
		builtCount = r.Take32();
		if (!r.bad && jobCount <= UG_JOBS && queueCount <= UG_JOBS && builtCount < UG_UNIT_IDS && (size_t)(r.end - r.at) == (size_t)builtCount * 4)
		{   // whole: a build whose unit is no longer on the unit, and a type the game has not, drop out at the next tick
			u->jobCount = (int)jobCount;
			memcpy(u->jobs, jobs, sizeof jobs[0] * jobCount);
			u->queueCount = 0;
			for (uint32_t i = 0; i < queueCount; i++)
				if (queue[i].type && queue[i].count)
					u->queue[u->queueCount++] = queue[i];
			for (uint32_t i = 0; i < builtCount; i++)
			{
				const uint32_t id = r.Take32();
				if (unit && id > 0 && id < UG_UNIT_IDS)
					s_builtBy[id] = (uint16_t)unit->UnitInGameIndex;
			}
			u->built = builtCount > 0;
			size -= block;
		}
	}
	block = mark = 0;
	if (all && size >= kMovesBlock)
	{
		memcpy(&block, all + size - 8, 4);
		memcpy(&mark, all + size - 4, 4);
	}
	if (mark == kMovesMark && block == kMovesBlock && !memcmp(all + size - block, &kMovesMark, 4))
	{
		Reader r = { all + size - block + 4, all + size - 8, false };
		float speed, turn;
		r.Take(&speed, 4);
		r.Take(&turn, 4);
		const int altitude = (int)r.Take32(), went = (int)r.Take32(), moving = (int)r.Take32();
		int goTo[3];
		r.Take(goTo, sizeof goTo);
		if (const UnitStruct* unit = UnitOf(u))         // the engine has made its orders again by now, before its script (0x487600)
			WentAtPlace(u, unit, went);
		if (moving > 0 && moving <= UG_MOVE_TAKEOFF + 1 && (moving != UG_MOVE_GOTO + 1 || OnMap(goTo[0] / 65536.0, goTo[2] / 65536.0)))
		{
			u->moving = moving;
			memcpy(u->goTo, goTo, sizeof goTo);
		}
		u->speedLimit = speed >= 0 && speed <= 1 ? speed : -1.0f;
		u->turnLimit = turn >= 0 && turn <= 1 ? turn : -1.0f;
		u->altitude = altitude >= 0 && altitude <= 10000 ? altitude : -1;
		if (u->speedLimit >= 0 || u->turnLimit >= 0 || u->altitude >= 0)
			HookMover();
		size -= block;
	}
	block = mark = 0;
	if (all && size >= 12)
	{
		memcpy(&block, all + size - 8, 4);
		memcpy(&mark, all + size - 4, 4);
	}
	if (mark == kDronesMark && block > 12 && block <= size && !memcmp(all + size - block, &kDronesMark, 4))
	{
		const UnitStruct* unit = UnitOf(u);
		if (unit && LuaDrones::Restore((uint16_t)unit->UnitInGameIndex, all + size - block + 4, block - 12))
			size -= block;
	}
	UgHostRestore(u->host, size ? bytes : NULL, size);
}

void LuaUnits::Announce()
{
	if (!InterlockedExchange(&g_news, 0))
		return;
	char line[200], shown[64];
	const bool show = Enabled() && !Networked();      // a network game's chat is the players': the log has the lines
	while (UgHostNews(line, sizeof line))
	{
		if (!show)
			continue;
		_snprintf_s(shown, _TRUNCATE, "Lua: %s", line);
		NewChatText(shown, 1, 0, 10);
		if (strlen(line) > sizeof shown - 6)        // the rest of a long one, on a line of its own
		{
			_snprintf_s(shown, _TRUNCATE, "  %s", line + sizeof shown - 6);
			NewChatText(shown, 1, 0, 10);
		}
	}
}

// +units reload [NAME], +units errors, +units time
void __stdcall LuaUnits::Command(char* argv[])
{
	const int count = *(const int*)(argv + 52);     // TA's token line: up to 52 texts, then how many
	const char* verb = count > 1 ? argv[1] : "";
	if (!Enabled())
		Say("Lua unit scripts run in a game.");
	else if (!_stricmp(verb, "reload") && Networked())
	{   // one machine alone would start its units' scripts again
		Say("Lua: unit scripts are read again in single-player games only.");
		IDDrawSurface::OutptFmtTxt("[Units] no reload in a network game");
	}
	else if (!_stricmp(verb, "reload"))
	{
		int loaded = 0, failed = 0;
		CobInterpreter::ReloadLua(count > 2 ? argv[2] : NULL, &loaded, &failed);
		if (failed)
			Say("Lua: unit scripts reloaded: %d, failed: %d (+units errors)", loaded, failed);
		else if (loaded || count <= 2)
			Say("Lua: unit scripts reloaded: %d", loaded);
		else
			Say("Lua: no %.20s.lua beside a unit's .cob", argv[2]);
	}
	else if (!_stricmp(verb, "errors"))
	{
		UgError e;
		int i = 0;
		for (; i < 6 && UgHostStarted() && UgHostErrors(i, &e); i++)
		{
			const char* end = strchr(e.text, '\n');
			Say("%s x%d: %.*s", e.kind, e.count, end ? (int)(end - e.text) : (int)strlen(e.text), e.text);
		}
		Say(i ? "Lua: the newest first; each in full in the log" : "Lua: no error in this game");
	}
	else if (!_stricmp(verb, "time"))
	{
		UgTime t = {};
		if (UgHostStarted())
			UgHostTime(&t);
		Say("Lua: unit scripts %d, units %d, threads %d, memory %u KB", t.kinds, t.units, t.threads, (unsigned)(t.memory >> 10));
		Say("Lua: %.3f ms a game tick for all unit scripts", t.msPerTick);
	}
	else
		Say("+units reload [NAME], +units errors, +units time");
}

#endif
