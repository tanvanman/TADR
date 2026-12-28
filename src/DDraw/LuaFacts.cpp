#include "config.h"

#if LUA_CORE

#include <string.h>
#include <stdio.h>
#include <initializer_list>

#include "oddraw.h"
#include "tamem.h"
#include "tafunctions.h"
#include "iddrawsurface.h"
#include "LuaFacts.h"
#include "taHPI.h"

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
	// out for the players of this computer alone.
	bool Rates(const PlayerStruct& p, LcResource* metal, LcResource* energy)
	{
		const PlayerResourcesStruct& r = p.PlayerRes;
		const bool known = p.My_PlayerType == Player_LocalHuman || p.My_PlayerType == Player_LocalAI;
		metal->income = known ? r.fMetalProduction : 0;
		metal->use = known ? r.fMetalExpense : 0;
		energy->income = known ? r.fEnergyProducton : 0;
		energy->use = known ? r.fEnergyExpense : 0;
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
int LuaFacts::Players(LcPlayer* out, int most, int viewed)
{
	const TAdynmemStruct* ta = Main();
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
		if (o->relation == LC_ENEMY)
			continue;
		o->seesEconomy = 1;
		Stored(p.PlayerRes, &o->metal, &o->energy);
		o->knowsRates = Rates(p, &o->metal, &o->energy) || !o->alive;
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
	{   // the unit its order is about, while that is still being built
		const UnitStruct* job = u->UnitOrders ? u->UnitOrders->AttackTargat : NULL;
		if (job && job != u && job->UnitID && job->UnitType && job->Nanoframe > 0)
		{
			CopyText(out->building, sizeof out->building, job->UnitType->UnitName, sizeof job->UnitType->UnitName);
			out->buildProgress = 1.0 - job->Nanoframe;
		}
	}
	return true;
}

const UnitDefStruct* LuaFacts::Type(const char* name)
{
	const TAdynmemStruct* ta = Main();
	const unsigned count = ta && ta->UnitDef ? ta->UNITINFOCount : 0;
	for (unsigned i = 1; name && i < count; i++)
		if (!_strnicmp(ta->UnitDef[i].UnitName, name, sizeof ta->UnitDef[i].UnitName))
			return &ta->UnitDef[i];
	return NULL;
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
	typedef void* (__cdecl *AllocateFn)(const char* what, size_t size);
	typedef void (__cdecl *FreeFn)(void* block);
}

void* LuaFacts::ReadArchived(const char* path, unsigned* size)
{
	if (size)
		*size = 0;
	OPENTAFILE* file = OpenInArchives(path);
	if (!file)
		return NULL;
	const int length = filelen_HPI(file);
	void* data = length > 0 ? reinterpret_cast<AllocateFn>(0x4D83B0)(path, (size_t)length) : NULL;
	if (data && read_HPI(file, data, length) != length)
	{
		reinterpret_cast<FreeFn>(0x4D85A0)(data);
		data = NULL;
	}
	fclose_HPI(file);
	if (data && size)
		*size = (unsigned)length;
	return data;
}

// The archives' own directories, as the engine holds them (docs/engine-map/process.md, the directory
// in memory), and not its list of files (0x4BC4B0, 0x4BC640): that copies a name of any length into
// the caller's 260 bytes.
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
