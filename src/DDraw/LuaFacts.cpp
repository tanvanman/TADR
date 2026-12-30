#include "config.h"

#if LUA_ENABLE

#include <string.h>
#include <stdio.h>
#include <stdint.h>
#include <algorithm>
#include <initializer_list>
#include <vector>

#include "oddraw.h"
#include "tamem.h"
#include "tafunctions.h"
#include "iddrawsurface.h"
#include "LuaFacts.h"
#include "taHPI.h"
#include "EngineFiles.h"
#include "CobInterpreter.h"
#include "LuaUnits.h"
#include "EconomyPanels.h"
#include "ExtraWeapons.h"

extern PALETTEENTRY TAPalette[];
bool TenPlayerReplay_IsFunnelPlayer(const PlayerStruct* player);     // its header takes min and max away

namespace
{
	TAdynmemStruct* Main() { return *TAmainStruct_PtrPtr; }

	void CopyText(char* to, size_t size, const char* from, size_t fromSize)
	{
		size_t n = 0;
		for (; n + 1 < size && n < fromSize && from[n]; n++)
			to[n] = from[n];
		to[n] = 0;
	}

	void Stored(const PlayerResourcesStruct& r, LcResource* metal, LcResource* energy)
	{
		metal->stored = r.fCurrentMetal;
		metal->storage = r.fMaxMetalStorage;
		energy->stored = r.fCurrentEnergy;
		energy->storage = r.fMaxEnergyStorage;
	}

	// What the player makes and uses a second; false, with zeros, while that is not known. TA works it
	// out for the players of this computer alone. screen: of others by what their machines send.
	bool Rates(const PlayerStruct& p, int slot, bool screen, LcResource* metal, LcResource* energy)
	{
		const PlayerResourcesStruct& r = p.PlayerRes;
		double made[2] = { r.fMetalProduction, r.fEnergyProducton }, spent[2] = { r.fMetalExpense, r.fEnergyExpense };
		bool known = p.My_PlayerType == Player_LocalHuman || p.My_PlayerType == Player_LocalAI;
		known = known || (screen && EconomyPanels::PacketRates(p, slot, made, spent));
		metal->income = known ? made[0] : 0;
		metal->use = known ? spent[0] : 0;
		energy->income = known ? made[1] : 0;
		energy->use = known ? spent[1] : 0;
		return known;
	}

	// UnitTypeMask_1: such units go by their player's name in a network game. TA's unit bar tests this
	// bit and the one above it (0x46AF64).
	const unsigned long SHOWS_PLAYER = UNITINFOMASK_1::showplayername | (UNITINFOMASK_1::showplayername << 1);

	int LC InfoOf(const char* name, LcUnitInfo* out) { return LuaFacts::UnitInfo(LuaFacts::Type(name), out); }
	int LC InfoCount() { return Main()->UNITINFOCount; }
	int LC InfoAt(int i, LcUnitInfo* out)
	{
		const UnitDefStruct* def = i > 0 && i < InfoCount() ? &Main()->UnitDef[i] : NULL;
		// Of two files with one name TA only ever uses the first. The types are in the order of
		// their names (the engine sorts them, 0x488B10 searches them so): the one before tells.
		const bool again = def && i > 1 && !_strnicmp(def[-1].UnitName, def->UnitName, sizeof def->UnitName);
		return def && !again ? LuaFacts::UnitInfo(def, out) : 0;
	}
}

// Everyone who plays or has played, and of each what TA shows: the scoreboard (0x494CE6) has kills
// and losses (it drops some defeated players, whose last ones it showed until then). An enemy's
// economy is in TA's memory too and must never get out of here.
int LuaFacts::Players(LcPlayer* out, int most, int viewed, bool screen)
{
	const TAdynmemStruct* ta = Main();
	const bool all = screen && EconomyPanels::Observing();
	if (viewed < 0 || viewed > 9)
		viewed = (unsigned char)ta->LOS_Sight_PlayerID % 10;
	int n = 0;
	bool me = false;
	for (int i = 0; i < 10 && n < most; i++)
	{
		const PlayerStruct& p = ta->Players[i];
		const PlayerInfoStruct* info = p.PlayerInfo;
		if (!info || !p.Name[0] || p.My_PlayerType == Player_none)
			continue;
		// TA sets WATCH for the defeated who stay, too; a spectator never had a unit
		if ((info->PropertyMask & WATCH) && !p.WholeUnitsCounters && !TenPlayerReplay_IsFunnelPlayer(&p))
			continue;
		LcPlayer* o = &out[n++];
		memset(o, 0, sizeof *o);
		o->id = i + 1;
		// the seat a replay is watched from can have a commander, yet is in no recorded game
		o->notInGame = DataShare->PlayingDemo && i == LocalShare->OrgLocalPlayerID && !TenPlayerReplay_IsFunnelPlayer(&p);
		CopyText(o->name, sizeof o->name, p.Name, sizeof p.Name);
		const unsigned side = (unsigned char)info->RaceSide;
		if (side < ta->RaceCounter && side < _countof(ta->RaceSideDataAry))
		{
			const RaceSideData& race = ta->RaceSideDataAry[side];
			CopyText(o->side, sizeof o->side, race.name, sizeof race.name);
			CopyText(o->prefix, sizeof o->prefix, race.nameprefix, sizeof race.nameprefix);
		}
		const PALETTEENTRY& c = TAPalette[GetPlayerDotColor(i)];
		o->color = c.peRed << 16 | c.peGreen << 8 | c.peBlue;
		o->relation = o->notInGame ? LC_NOBODY : i == viewed ? LC_ME
			: ta->Players[viewed].AllyFlagAry[i] && p.AllyFlagAry[viewed] ? LC_ALLY : LC_ENEMY;
		me |= o->relation == LC_ME;
		o->ai = p.My_PlayerType == Player_LocalAI || p.My_PlayerType == Player_RemoteAI;
		o->alive = p.PlayerActive && !(p.WholeUnitsCounters > 0 && p.UnitsNumber <= 0);
		const bool commanders = ta->ActiveCommanderDeath == 2;      // the game counts only those
		o->kills = commanders ? p.Kills_Last : p.Kills;
		o->losses = commanders ? p.Losses_Last : p.Losses;
		if (!all && o->relation == LC_ENEMY)
			continue;
		o->seesEconomy = 1;
		Stored(p.PlayerRes, &o->metal, &o->energy);
		o->knowsRates = Rates(p, i, screen, &o->metal, &o->energy) || !o->alive;
		if (i != viewed && !o->alive)                        // TA leaves a defeated player's last ones
			o->metal.income = o->metal.use = o->energy.income = o->energy.use = 0;
	}
	for (int i = 0; i < n && !me; i++)
		out[i].relation = LC_NOBODY;
	return n;
}

bool LuaFacts::Player(int slot, LcPlayer* out, int viewed)
{
	LcPlayer all[LC_MAX_PLAYERS];
	const int n = Players(all, LC_MAX_PLAYERS, viewed);
	for (int i = 0; i < n; i++)
		if (all[i].id == slot + 1)
		{
			*out = all[i];
			return true;
		}
	return false;
}

// What TA's own unit bar (0x46A860) would tell `viewer` of the unit, under the same rules.
bool LuaFacts::Unit(UnitStruct* u, PlayerStruct* viewer, LcUnit* out)
{
	const UnitDefStruct* def = u->UnitType;
	const bool mine = viewer && u->cOwnerID == (unsigned char)(viewer - Main()->Players);
	if (!u->UnitID || !def || !viewer || (!mine && !CheckUnitInPlayerLOS(viewer, u)))
		return false;
	const bool all = mine || (Main()->GameStateMask & 2) != 0;     // bit 1: TA's debug display
	const bool hides = (def->UnitTypeMask_0 & UNITINFOMASK_0::hidedamage) != 0;
	memset(out, 0, sizeof *out);
	out->id = u->UnitInGameIndex;
	out->player = u->cOwnerID < 10 ? u->cOwnerID + 1 : 0;
	out->mine = mine;
	// a decoy must not be told from what it plays
	if (mine || !hides)
		CopyText(out->name, sizeof out->name, def->UnitName, sizeof def->UnitName);
	CopyText(out->title, sizeof out->title, def->Name, sizeof def->Name);
	if (u->Owner_PlayerPtr0)
	{
		const GameingState* game = Main()->GameingState_Ptr;
		if (game && game->State == gameingstate::MULTI && (def->UnitTypeMask_1 & SHOWS_PLAYER))
			CopyText(out->title, sizeof out->title, u->Owner_PlayerPtr0->Name, sizeof u->Owner_PlayerPtr0->Name);
	}
	out->seesHealth = mine || !hides;
	out->maxHealth = def->nMaxHP;
	out->health = max(0, min((int)u->Health, out->maxHealth));
	out->progress = u->Nanoframe != 0.0f ? min(1.0 - u->Nanoframe, 0.9999) : 1.0;
	out->seesEconomy = all;
	out->kills = u->Kills;
	out->energyMake = u->EnergyMake;
	out->energyUse = u->EnergyUse;
	out->metalMake = u->MetalMake;
	out->metalUse = u->MetalUse;
	if (mine)
	{   // the unit its order is about, while that is still being built; else the one it began first of those on
		// its pieces: a carrier's list has the newest at its front (0x48AC7C)
		const UnitStruct* job = u->UnitOrders ? u->UnitOrders->AttackTargat : NULL;
		if (!job || !(job->Nanoframe > 0))
			for (const UnitStruct* c = NextCarried(u, NULL); c; c = NextCarried(u, c))
				if (c->Nanoframe > 0)
					job = c;
		if (job && job != u && job->UnitID && job->UnitType && job->Nanoframe > 0)
		{
			CopyText(out->building, sizeof out->building, job->UnitType->UnitName, sizeof job->UnitType->UnitName);
			out->buildProgress = 1.0 - job->Nanoframe;
		}
	}
	return true;
}

// By the engine's own search of its types, which it has sorted by name before any script is read.
const UnitDefStruct* LuaFacts::Type(const char* name)
{
	const TAdynmemStruct* ta = Main();
	char copy[33];
	if (!ta || !ta->UnitDef || !name || !*name)
		return NULL;
	strncpy_s(copy, name, _TRUNCATE);
	const unsigned id = UnitName2ID(copy) & 0xFFFF;
	return id && id < ta->UNITINFOCount ? &ta->UnitDef[id] : NULL;
}

int LuaFacts::UnitInfo(const UnitDefStruct* def, LcUnitInfo* out)
{
	if (!def)
		return 0;
	CopyText(out->name, sizeof out->name, def->UnitName, sizeof def->UnitName);
	CopyText(out->title, sizeof out->title, def->Name, sizeof def->Name);
	CopyText(out->description, sizeof out->description, def->UnitDescription, sizeof def->UnitDescription);
	out->metal = def->buildcostmetal;
	out->energy = def->buildcostenergy;
	out->buildTime = def->buildtime;
	out->health = def->nMaxHP;
	out->mobile = def->bmcode != 0;
	out->builds = (def->UnitTypeMask_0 & UNITINFOMASK_0::builder) && def->nWorkerTime > 0;
	// a slot without a weapon may have the null record, whose ID is 0 (read at 0x49E0C2)
	for (const WeaponStruct* weapon : { def->weapon1, def->weapon2, def->weapon3 })
		if (weapon && weapon->ID)
		{
			out->armed = 1;
			out->range = max(out->range, (int)weapon->Range);
		}
	out->makesMetal = def->makesmetal != 0;
	out->makes = -1;                                // the build menus tell, where a host reads them
	out->metalMake = def->metalmake;
	out->energyMake = def->energymake - min(def->energyuse, 0.0f);     // a solar collector "uses" less than nothing
	out->extractsMetal = def->extractsmetal;
	out->windPower = def->windgenerator;
	out->tidalPower = def->tidalgenerator;
	out->metalStorage = def->metalstorage;
	out->energyStorage = def->energystorage;
	out->radar = def->nRadarDistance;
	out->sonar = def->nSonarDistance;
	out->jammer = max(def->radardistancejam, def->sonardistancejam);
	out->sight = def->nSightDistance;
	out->flies = (def->UnitTypeMask_0 & canfly) != 0;
	out->hovers = (def->UnitTypeMask_0 & canhover) != 0;
	out->water = (short)def->minwaterdepth > 0;
	out->cloaks = def->cloakcost > 0;
	out->speed = def->bmcode ? (int)def->lRawSpeed_maxvelocity / 65536.0 * 30 : 0;     // 30 steps a second
	out->footX = def->FootX;
	out->footY = def->FootY;
	CopyText(out->side, sizeof out->side, def->Side, sizeof def->Side);
	return 1;
}

// A weapon by its name, as the engine finds the one a unit file names (0x49E5B0, which answers
// its first record, the "no weapon", for a name it has not).
static int LC WeaponInfoOf(const char* name, LcWeaponInfo* out)
{
	typedef WeaponStruct* (__stdcall *WeaponByNameFn)(const char* name);
	TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
	if (!ta || !name || !*name)
		return 0;
	const WeaponStruct* w = reinterpret_cast<WeaponByNameFn>(0x0049E5B0u)(name);
	if (!w || !w->ID)                       // the empty weapon, for a name no weapon has
		return 0;
	const unsigned mask = w->WeaponTypeMask;
	strncpy_s(out->name, w->WeaponName, _TRUNCATE);
	_strupr_s(out->name);
	strncpy_s(out->title, w->WeaponDescription, _TRUNCATE);
	out->range = w->Range;
	out->damage = w->Damage;
	out->areaOfEffect = w->AOE;
	out->reload = w->reloadtime / 30.0;
	out->velocity = w->weaponvelocity / 65536.0 * 30;
	out->energy = w->energypershot;
	out->metal = w->metalpershot;
	out->turret = (mask & WTM_Turret) != 0;
	out->ballistic = (mask & WTM_Ballistic) != 0;
	out->lineOfSight = (mask & WTM_LineOfSight) != 0;
	out->vlaunch = (mask & WTM_VLaunch) != 0;
	out->beam = (mask & WTM_BeamWeapon) != 0;
	out->tracks = (mask & WTM_Tracks) != 0;
	out->dropped = (mask & WTM_Dropped) != 0;
	out->stockpile = (mask & WTM_Stockpile) != 0;
	out->commandFire = (mask & WTM_CommandFire) != 0;
	out->paralyzer = (mask & WTM_Paralyzer) != 0;
	out->toAir = (mask & WTM_ToAirWeapon) != 0;
	out->underwater = (mask & WTM_WaterWeapon) != 0;
	return 1;
}

const LcFacts* LuaFacts::Facts()
{
	static const LcFacts facts = { InfoOf, InfoCount, InfoAt, NULL, WeaponInfoOf };
	return &facts;
}

// ---- a unit in play ----

// By the test the engine's own readers of a script's unit number make (0x480868..0x4808A4).
UnitStruct* LuaFacts::UnitAt(int id)
{
	const TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
	if (!ta || !ta->BeginUnitsArray_p || id <= 0 || (unsigned)id >= ta->UnitArraySlots)
		return NULL;
	UnitStruct* unit = &ta->BeginUnitsArray_p[id];
	return (unit->UnitSelected & UnitAlive_State) ? unit : NULL;
}

// The velocity is what the place changed by in the last tick (LuaUnits::Tick), whatever moved the
// unit: its own drive, a transport, a blast. Of a unit without a Lua script it is what its mover goes
// at (+0x08, 65536 a map pixel, a tick), or its carrier's.
void LuaFacts::Place(const UnitStruct* unit, double xyz[3], double* heading, double velocity[3])
{
	xyz[0] = (unit->XPos << 16 | unit->XPos__) / 65536.0;
	xyz[1] = (unit->ZPos << 16 | unit->ZPos__) / 65536.0;       // the height
	xyz[2] = (unit->YPos << 16 | unit->YPos__) / 65536.0;
	const UnitStruct* goes = unit->TransporterUnit_p && !LuaUnits::HostOf(unit) ? unit->TransporterUnit_p : unit;
	const bool counted = LuaUnits::HostOf(goes) != NULL;
	for (int i = 0; velocity && i < 3; i++)
	{
		const int tick = counted ? LuaUnits::Step(goes, i) : goes->Mover ? goes->Mover->Velocity[i] : 0;
		velocity[i] = tick / 65536.0 * 30;
	}
	// 0 towards +z and 90 towards +x, as unit:AngleTo counts: the engine's word is half a turn on from
	// that (a unit as it is made faces +z with 0x8000; one that goes towards +x and +z alike has 0xA059)
	// [MEASURED 2026-12-22, checks/reads.lua]
	if (heading)
		*heading = (short)(unit->Turn.Y - 0x8000) * 360.0 / 65536.0;
}

bool LuaFacts::Paralysed(const UnitStruct* unit) { return (unit->cIsCloaked & UnitParalyzed_State2) != 0; }

int LuaFacts::LayerOf(const UnitStruct* unit)
{
	if (!unit)
		return LC_LAYER_GROUND;
	if (unit->TransporterUnit_p)
		return LC_LAYER_CARRIED;
	return (unit->UnitSelected & UnitLayer_Mask) == UnitLayer_Air ? LC_LAYER_AIR : LC_LAYER_GROUND;
}

bool LuaFacts::OnMap(const double xz[2])
{
	const TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
	return xz[0] >= 0 && xz[1] >= 0 && xz[0] < ta->FeatureMapSizeX * 16.0 && xz[1] < ta->FeatureMapSizeY * 16.0;
}

void LuaFacts::PointOf(const double xz[2], int out[3])
{
	out[0] = (int)(xz[0] * 65536.0);
	out[2] = (int)(xz[1] * 65536.0);
	out[1] = 0;
	const int ground = GetPosHeight(reinterpret_cast<Position_Dword*>(out));
	out[1] = (ground > 0 ? ground : 0) << 16;
}

// The unit its order is about: a transport's passenger while the engine asks where to carry it
// (VTOL_Pickup 0x4111B0 reads the order's +0x16 so).
int LuaFacts::AboutOf(const UnitStruct* unit)
{
	const UnitOrdersStruct* order = unit ? unit->UnitOrders : NULL;
	const UnitStruct* target = order ? order->AttackTargat : NULL;
	const TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
	if (!target || target < ta->BeginUnitsArray_p || target >= ta->BeginUnitsArray_p + ta->UnitArraySlots)
		return 0;
	const int id = (int)(target - ta->BeginUnitsArray_p);
	return UnitAt(id) == target ? id : 0;
}

UnitStruct* LuaFacts::NextCarried(const UnitStruct* carrier, const UnitStruct* c)
{
	const TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
	UnitStruct* next = c ? c->pNextUnitInSortBucket : carrier->FirstTransportedUnit_p;
	return next && next >= ta->BeginUnitsArray_p && next < ta->BeginUnitsArray_p + ta->UnitArraySlots && next->TransporterUnit_p == carrier ? next : NULL;
}

const COBHandle* LuaFacts::HandleOf(int action)
{
	const COBHandle* begin = COBSciptHandler_Begin ? *COBSciptHandler_Begin : NULL;
	const COBHandle* end = COBSciptHandler_End ? *COBSciptHandler_End : NULL;
	return begin && action >= 0 && action < end - begin ? begin + action : NULL;
}

int LuaFacts::OrderOf(const UnitStruct* unit, LcOrder* out)
{
	const UnitOrdersStruct* order = unit ? unit->UnitOrders : NULL;
	const COBHandle* handle = order ? HandleOf(order->COBHandler_index) : NULL;
	if (!handle)
		return 0;
	strncpy_s(out->kind, handle->displayName ? handle->displayName : "", _TRUNCATE);
	out->unit = AboutOf(unit);
	out->x = (order->Pos.X << 16 | order->Pos.x_) / 65536.0;
	out->y = (order->Pos.Z << 16 | order->Pos.z_) / 65536.0;
	out->z = (order->Pos.Y << 16 | order->Pos.y_) / 65536.0;
	return 1;
}

int LuaFacts::CobGet(const UnitStruct* unit, int id, int* value)
{
	if (!unit || !unit->UnkPTR2)
		return 0;
	*value = CobInterpreter::Get(unit->UnkPTR2, id, 0, 0, 0, 0);
	return 1;
}

// How far apart two units are on the map, in map pixels, squared.
double LuaFacts::Apart(const UnitStruct* a, const UnitStruct* b)
{
	const double dx = (double)a->XPos - b->XPos, dz = (double)a->YPos - b->YPos;
	return dx * dx + dz * dz;
}

// A slot of a unit without a weapon there holds the engine's first weapon type, its "no weapon".
// The weapon the unit's type gives slot i, from 0; null for none. The unit's own slot holds the
// same once the engine has filled it (0x49E070), which is after it has started the unit's Create.
const WeaponStruct* LuaFacts::TypeWeapon(const UnitStruct* unit, int i)
{
	const TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
	const UnitDefStruct* def = unit ? unit->UnitType : NULL;
	const WeaponStruct* weapon = NULL;
	if (!def || i < 0)
		return NULL;
	if (i < 3)
		weapon = i == 0 ? def->weapon1 : i == 1 ? def->weapon2 : def->weapon3;
#if EXTRA_WEAPONS_ENABLE
	else if (ExtraWeapons::Installed())
		weapon = ExtraWeapons::TypeWeaponOf(unit, i);
#endif
	return weapon && weapon->ID ? weapon : NULL;
}

// Slot `i` of the unit, from 0; null past the unit's last.
UnitWeaponSlot* LuaFacts::SlotAt(UnitStruct* unit, int i)
{
	return unit ? ExtraWeapons::Slot(unit, i) : NULL;
}

// The slot's weapon; null for an empty slot, which holds the engine's empty weapon type, the one of
// ID 0. Its place tells nothing: Total Mayhem's exe keeps the weapon types outside the main block.
const WeaponStruct* LuaFacts::WeaponAt(UnitStruct* unit, int i)
{
	const UnitWeaponSlot* s = SlotAt(unit, i);
	return s && (s->Flags & UWS_Present) && s->Weapon && s->Weapon->ID ? s->Weapon : NULL;
}

int LuaFacts::WeaponName(const UnitStruct* unit, int slot, char name[32])
{
	const WeaponStruct* w = TypeWeapon(unit, slot - 1);
	if (!w)
		return 0;
	strncpy_s(name, 32, w->WeaponName, _TRUNCATE);
	_strupr_s(name, 32);
	return 1;
}

int LuaFacts::WeaponTarget(UnitStruct* unit, int slot, int* other, double xyz[3])
{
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

int LuaFacts::WeaponReload(UnitStruct* unit, int slot, int* stock)
{
	const WeaponStruct* w = WeaponAt(unit, slot - 1);
	if (!w)
		return -1;
	const UnitWeaponSlot* s = SlotAt(unit, slot - 1);
	*stock = (w->WeaponTypeMask & WTM_Stockpile) ? s->Stockpile : -1;
	return s->Reload;
}

// ---- which units ----

// A player's own stretch of the unit array, where it gives one that lies inside the array; else
// all of it.
void LuaFacts::StretchOf(const PlayerStruct& player, int* first, int* last)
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
static const unsigned* CategoryMask(const char* name, unsigned* types)
{
	struct Entry { const char* name; const uint32_t* mask; };
	const Entry* at = *reinterpret_cast<const Entry* const*>(0x51E6B4);
	const Entry* end = *reinterpret_cast<const Entry* const*>(0x51E6B8);
	const unsigned char* push = reinterpret_cast<const unsigned char*>(0x488CC2);
	const unsigned bytes = push[0] == 0x68 ? *reinterpret_cast<const uint32_t*>(push + 1) : 0x40;
	if (!at || end < at || (size_t)(end - at) > 4096)
		return NULL;
	*types = bytes * 8;
	while (at < end)                                // the halves, as 0x488C50 does
	{
		const Entry* half = at + (end - at) / 2;
		const int off = half->name ? _stricmp(half->name, name) : 0;
		if (!off)
			return half->name ? reinterpret_cast<const unsigned*>(half->mask) : NULL;
		if (off < 0)
			at = half + 1;
		else
			end = half;
	}
	return NULL;
}

// What a player's units are to another player: an ally is one the first counts as one, as its
// units' own fire goes by.
int LuaFacts::OwnerBit(int mine, int theirs)
{
	const TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
	if (mine >= 10 || theirs >= 10)
		return 0;
	return mine == theirs ? LC_OWNER_ME : ta->Players[mine].AllyFlagAry[(BYTE)ta->Players[theirs].PlayerAryIndex] ? LC_OWNER_ALLY : LC_OWNER_ENEMY;
}

LuaFacts::Which::Which(int player_, const LcFilter* f_, bool screen_) : player(player_), screen(screen_), f(f_), near_(UnitAt(f_->near_)), mask(NULL), types(0)
{
	if (f->category[0])
		mask = CategoryMask(f->category, &types);
}

bool LuaFacts::Which::Passes(const UnitStruct* unit) const
{
	if (!unit || !unit->UnitType || !(OwnerBit(player, unit->cOwnerID) & (f->owners ? f->owners : LC_OWNER_ME)))
		return false;
	const UnitDefStruct* def = unit->UnitType;
	if (screen && (f->name[0] || f->category[0]) && unit->cOwnerID != player && (def->UnitTypeMask_0 & UNITINFOMASK_0::hidedamage))
		return false;
	if (f->name[0] && _strnicmp(f->name, def->UnitName, sizeof def->UnitName))
		return false;
	if (f->selected && (f->selected == LC_SELECTED) != ((unit->UnitSelected & UnitSelected_State) != 0 && unit->cOwnerID == player))
		return false;
	if (f->builtBy)
	{
		if (screen && unit->cOwnerID != player)      // who built an enemy's unit is not on the screen
			return false;
		if (LuaUnits::BuiltBy((uint16_t)unit->UnitInGameIndex) != f->builtBy)
			return false;
	}
	if (f->category[0] && !(mask && def->UnitTypeID < types && ((mask[def->UnitTypeID >> 5] >> (def->UnitTypeID & 31)) & 1)))
		return false;
	return f->within < 0 || (near_ && Apart(near_, unit) <= (double)f->within * f->within);
}

int LuaFacts::Units(int player, const LcFilter* f, bool screen, int* ids, int room)
{
	struct Found { int id; double far2; };
	static std::vector<Found> found;
	const UnitStruct* near_ = UnitAt(f->near_);
	TAdynmemStruct* ta = Main();
	if (player < 0 || player >= 10 || (f->near_ && !near_))
		return 0;
	const Which which(player, f, screen);
	found.clear();
	for (int p = 0; p < 10; p++)
	{
		const int is = OwnerBit(player, p);
		if (!(is & (f->owners ? f->owners : LC_OWNER_ME)))
			continue;
		int first, last;
		StretchOf(ta->Players[p], &first, &last);
		for (int id = first; id <= last; id++)
		{
			UnitStruct* unit = UnitAt(id);
			if (!unit || unit->cOwnerID != p || !which.Passes(unit))
				continue;
			if (is != LC_OWNER_ME && (screen || is != LC_OWNER_ALLY) && !CheckUnitInPlayerLOS(&ta->Players[player], unit))
				continue;
			found.push_back({ id, near_ ? Apart(near_, unit) : 0 });
		}
	}
	std::sort(found.begin(), found.end(), [](const Found& a, const Found& b) { return a.far2 < b.far2 || (a.far2 == b.far2 && a.id < b.id); });
	for (int i = 0; i < (int)found.size() && i < room; i++)
		ids[i] = found[i].id;
	return (int)found.size();
}

// ---- files ----

namespace
{
	// 0x4BB2E0 gives the mode to fopen for a loose file alone, and fopen opens nothing with an empty
	// one: so the file is looked for in the archives only.
	OPENTAFILE* OpenInArchives(const char* path) { return fopen_HPI(const_cast<char*>(path), const_cast<char*>("")); }

#pragma pack(push, 1)
	enum { ARCHIVE_FOLDER = 1 };
	struct ArchiveEntry { const char* name; const void* child; unsigned char flags; };      // child: a folder's ArchiveFolder
	struct ArchiveFolder { int count; const ArchiveEntry* first; };
	struct ArchiveDirectory { char head[0x10]; const ArchiveFolder* root; };
	struct Archive { void* file; int field_4; const ArchiveDirectory* directory; };
#pragma pack(pop)
	static_assert(sizeof(ArchiveEntry) == 9 && offsetof(TAProgramStruct, HAPIFILE_array) == 0x618, "the engine's");
	typedef const ArchiveFolder* (__stdcall *FindFolderFn)(const ArchiveFolder* root, const char* path);    // path: with its last backslash
	const size_t kArchivedPath = 160;

	// path: the folder's, `at` characters with its backslash.
	void EachIn(const ArchiveFolder* folder, char (&path)[kArchivedPath], size_t at, int depth, int deep, void (*each)(const char* path, int depth))
	{
		for (int i = 0; i < folder->count; i++)
		{
			const ArchiveEntry& entry = folder->first[i];
			const size_t length = strlen(entry.name);
			const bool inner = (entry.flags & ARCHIVE_FOLDER) != 0;
			if (!length || at + length + (inner ? 2 : 1) > sizeof path)
				continue;
			memcpy(path + at, entry.name, length + 1);
			if (!inner)
				each(path, depth);
			else if (entry.child && depth < deep)
			{
				memcpy(path + at + length, "\\", 2);
				EachIn(static_cast<const ArchiveFolder*>(entry.child), path, at + length + 1, depth + 1, deep, each);
			}
		}
	}
}

void* LuaFacts::ReadArchived(const char* path, unsigned* size)
{
	if (size)
		*size = 0;
	OPENTAFILE* file = OpenInArchives(path);
	if (!file)
		return NULL;
	const int length = filelen_HPI(file);
	void* data = length > 0 ? AllocOrNull(path, (DWORD)length) : NULL;
	if (data && read_HPI(file, data, length) != length)
	{
		EngineFree(data);
		data = NULL;
	}
	fclose_HPI(file);
	if (data && size)
		*size = (unsigned)length;
	return data;
}

bool LuaFacts::InArchives(const char* path)
{
	OPENTAFILE* file = OpenInArchives(path);
	if (file)
		fclose_HPI(file);
	return file != NULL;
}

// The archives' own directories, as the engine holds them (docs/engine-map/process.md, the directory
// in memory), and not its list of files (0x4BC4B0, 0x4BC640), which has loose files in it too.
void LuaFacts::EachArchived(const char* folder, int deep, void (*each)(const char* path, int depth))
{
	const TAProgramStruct* program = *TAProgramStruct_PtrPtr;
	const Archive* const* archives = program ? reinterpret_cast<const Archive* const*>(program->HAPIFILE_array) : NULL;
	char path[kArchivedPath];
	if (_snprintf_s(path, _TRUNCATE, "%s\\", folder) < 0)
		return;
	const size_t at = strlen(path);
	for (int i = 0; archives && i < program->HAPIFILECount; i++)
	{
		const ArchiveFolder* root = archives[i] && archives[i]->directory ? archives[i]->directory->root : NULL;
		path[at] = 0;
		if (const ArchiveFolder* found = root ? reinterpret_cast<FindFolderFn>(0x4BC800)(root, path) : NULL)
			EachIn(found, path, at, 0, deep, each);
	}
}

#endif
