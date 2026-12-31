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

/* Where a unit is. */
enum { LC_LAYER_GROUND, LC_LAYER_AIR, LC_LAYER_CARRIED };

/* A unit's current order: the engine's name for it, the unit it is about (0: none) and its point. */
typedef struct LcOrder { char kind[32]; int unit; double x, y, z; } LcOrder;

/* Which units: of this type, of this category in their unit files, within this many map pixels (-1:
   any distance) of the unit numbered `near` (0: no matter where), built on a piece of the unit of
   this number (0: by anyone), of whom, seen from the player that asks (0: its own), and selected by
   it or not (0: no matter). An empty text: any. */
enum { LC_OWNER_ME = 1, LC_OWNER_ALLY = 2, LC_OWNER_ENEMY = 4 };
enum { LC_SELECTED = 1, LC_NOT_SELECTED };
typedef struct LcFilter { char name[32], category[32]; int within, near_, builtBy, owners, selected; } LcFilter;

/* What Game.Units needs of a host. Units go by their numbers in the game.
   unitGiven: the unit at stack place i; 0: that is none. units: those that pass, into ids while there
   is room; how many. passes: one unit, seen or not. hostOf: the unit it is on or belongs to, 0: none.
   roleOf: what it is there, NULL: nothing. typeName: "" for one that hides it. push: a list of units. */
typedef struct LcUnitsHost
{
	const LcFacts *facts;
	const char *example;                        /* a unit in the words of an error */
	int selects;                                /* the host knows what the player has selected */
	int (*unitGiven)(lua_State *L, int i);
	int (*units)(const LcFilter *f, int *ids, int room);
	int (*passes)(int id, const LcFilter *f);
	int (*hostOf)(int id);
	const char *(*roleOf)(int id);
	void (*typeName)(int id, char name[32]);
	void (*push)(lua_State *L, const int *ids, int count);
} LcUnitsHost;
/* Game.Units([filter]), its argument at 1. */
int LC LcUnitsCall(lua_State *L, const LcUnitsHost *h);
/* One field of a filter that the game answers by itself, its value on top: 1, and it is in f; 0 for
   any other field. And a text of 1 to 31 bytes on top, for the filter's `key`. */
int LC LcFilterField(lua_State *L, const LcUnitsHost *h, const char *key, LcFilter *f);
void LC LcFilterText(lua_State *L, const char *key, char to[32]);

/* One field of a player, by its name, as LcUnitField below. */
int LC LcPlayerField(lua_State *L, const LcPlayer *p, const char *field);
/* One field of a unit, by its name: 1 and the value; 0 and nothing for a name it has not, or a fact
   the game would not show. Its owner is the host's to give (`player`). */
int LC LcUnitField(lua_State *L, const LcUnit *u, const char *field);

/* The values of the fields whose facts each host asks its game for itself. LcPushOrder: a table, which
   has no place for an order without one (a unit that stands by, a wait); the unit it is about is the host's to set.
   LcPushState: 1 and the value, 0 and nothing for a number the state has not; LC_STATES: COB's numbers for them. */
enum { LC_STATE_ON, LC_STATE_ARMORED, LC_STATE_BUSY, LC_STATE_BUILDSTANCE, LC_STATE_YARDOPEN, LC_STATE_BUGGEROFF, LC_STATE_FIRE, LC_STATE_MOVE, LC_STATE_COUNT };
extern const int LC_STATES[LC_STATE_COUNT];
typedef struct LcQueued { char name[32]; int count; } LcQueued;         /* a type in a build queue, and how many */
enum { LC_VALUE_FALSE, LC_VALUE_TRUE, LC_VALUE_NUMBER, LC_VALUE_TEXT };
typedef struct LcValue { char name[32]; int is; double number; char text[33]; } LcValue;        /* of a unit's menu */
void LC LcPushLayer(lua_State *L, int layer);
void LC LcPushOrder(lua_State *L, const LcOrder *o);
int LC LcPushState(lua_State *L, int state, int v);
void LC LcPushQueue(lua_State *L, const LcQueued *q, int count);
void LC LcPushValue(lua_State *L, const LcValue *v);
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
