#ifndef LUA_FACTS_H
#define LUA_FACTS_H
/* What a script is told of the game's players, units and unit types, as Lua tables: one set of
   names and one set of rules for every host. A host's game fills the records; this makes the
   tables. With core.h, in the DLL when a host is. */
#include "core.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct LcResource { double stored, storage, income, use; } LcResource;

enum { LC_NOBODY, LC_ME, LC_ALLY, LC_ENEMY };
enum { LC_MAX_PLAYERS = 10 };

typedef struct LcPlayer
{
	int id;                                     /* 1.. */
	char name[32], side[32], prefix[8];         /* prefix: how the names of the side's art begin */
	unsigned color;                             /* 0xRRGGBB */
	int relation;                               /* LC_NOBODY: there is no "me" to relate to */
	int ai, alive, kills, losses;
	int notInGame;                              /* only owns units here */
	int seesEconomy, knowsRates;                /* knowsRates: income and use are known by now */
	LcResource metal, energy;
} LcPlayer;

typedef struct LcUnit
{
	int id, player;                             /* player: its owner's id; 0: no one's */
	char name[32], title[32];
	int mine, seesHealth, seesEconomy;          /* what the game would show of it */
	int health, maxHealth, kills;
	double progress;                            /* 0..1 while it is being built, and exactly 1 once it is finished */
	double metalMake, metalUse, energyMake, energyUse;
	char building[32];                          /* the type it is building, or "" */
	double buildProgress;                       /* 0..1 of that */
} LcUnit;

typedef struct LcUnitInfo
{
	char name[32], title[32], description[64];
	double metal, energy, buildTime;
	int health;
	int mobile, builds, armed, makesMetal;      /* makesMetal: out of energy */
	int makes;                                  /* how many types it can build; -1: ask LcFacts' builds */
	double metalMake, energyMake, extractsMetal, windPower, tidalPower, metalStorage, energyStorage;
	int radar, sonar, jammer;                   /* their reach */
	int sight, range;                           /* range: of the weapon that reaches farthest */
	int flies, hovers, water, cloaks;           /* water: it needs some to stand or swim in */
	double speed;                               /* map pixels a second */
	int footX, footY;                           /* map squares it stands on */
	char side[8];
} LcUnitInfo;

/* A weapon, as its file describes it. range, areaOfEffect: map pixels. reload: seconds. velocity:
   map pixels a second. */
typedef struct LcWeaponInfo
{
	char name[32], title[64];
	int range, damage, areaOfEffect;
	double reload, velocity, energy, metal;     /* energy, metal: what a shot costs */
	int turret, ballistic, lineOfSight, vlaunch, beam, tracks, dropped;
	int stockpile, commandFire, paralyzer, toAir, underwater;
} LcWeaponInfo;

/* What the mod's files say of unit types. builds: whether builder's menu has type; with type NULL,
   how many types it has. NULL where the host's game does not know the menus: `makes`, `builtBy`
   and `canBuild` are then not there. */
typedef struct LcFacts
{
	int (LC *unitInfo)(const char *name, LcUnitInfo *out);
	int (LC *infoCount)(void);
	int (LC *infoAt)(int i, LcUnitInfo *out);
	int (LC *builds)(const char *builder, const char *type);
	int (LC *weaponInfo)(const char *name, LcWeaponInfo *out);  /* NULL where the host's game has no weapons to tell of */
} LcFacts;

void LC LcPushPlayer(lua_State *L, const LcPlayer *p);          /* a table */
/* One field of a player, by its name, as LcUnitField below. */
int LC LcPlayerField(lua_State *L, const LcPlayer *p, const char *field);
/* One field of a unit, by its name: 1 and the value; 0 and nothing for a name it has not, or a fact
   the game would not show. Its owner is the host's to give (`player`). */
int LC LcUnitField(lua_State *L, const LcUnit *u, const char *field);
void LC LcPushUnitInfo(lua_State *L, const LcFacts *g, LcUnitInfo *t);
/* Whether a unit type fits the filter at stack place i, every criterion of it. t NULL: only looks for
   mistakes in the filter, which are errors. */
int LC LcInfoFits(lua_State *L, const LcFacts *g, int i, LcUnitInfo *t);
/* Game.UnitInfo(name [, filter]) and Game.UnitInfo(filter [, sort]), its arguments at 1 and 2. */
int LC LcUnitInfoCall(lua_State *L, const LcFacts *g);
void LC LcPushWeaponInfo(lua_State *L, const LcWeaponInfo *w);  /* a table */

#ifdef __cplusplus
}
#endif
#endif
