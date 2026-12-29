/* In the DLL only with LUA_UNIT_SCRIPTS_ENABLE; host_test.py builds it alone, with UG_STANDALONE. */
#ifndef UG_STANDALONE
#include "../DDraw/config.h"
#endif
#if defined(UG_STANDALONE) || LUA_UNIT_SCRIPTS_ENABLE
#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <math.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"
#include "host.h"
#include "../lua/core.h"

#define MAX_KINDS 2048
#define MAX_TWEENS 256                          /* timed moves of one unit at once */
#define MAX_ARGUMENTS 16                        /* of a thread */
#define MAX_ERRORS 64                           /* kept for the player */
#define MAX_NEWS 8
#define BROKEN_AT 100                           /* errors of one kind in a game */
#define MAX_INCLUDES 16                         /* files, each included by the one before */
#define UG_OFFERED 8
#define MAX_CARRIED 64                          /* on a unit, that script:UnitArrived and UnitLeft tell of */
#define NEARBY 256                              /* map pixels: how far from the unit one is that it takes aboard with no order */
#define MEMORY_LIMIT (128u << 20)               /* all the unit scripts' Lua memory */
#define BUDGET 1000000                          /* Lua instructions in one call */
#define TICKS 30.0                              /* a game second */
#define ANGLE (65536.0 / 360.0)                 /* a degree, in the engine's turn of 65536 */
#define LINEAR 163840.0                         /* what a .bos writes as [1]: 2.5 map pixels of 65536 */
#define REACH 13000.0                             /* the farthest move, which LINEAR still keeps in 32 bits */
#define FAST 1000000.0                          /* the fastest turn, degrees a second */

enum { T_FREE, T_READY, T_SLEEP, T_TURN, T_MOVE, T_CALL, T_RUNNING };
typedef struct Thread
{
	lua_State *co;
	int ref;                                    /* keeps the coroutine */
	int tags;                                   /* the set it listens for, or LUA_NOREF */
	int state, wake, piece, axis;               /* axis -1: any of the three */
	unsigned callback;                          /* who gets its result */
	unsigned serial;                            /* which thread of the game's it is: a slot is used again */
	int callee;                                 /* T_CALL: the slot of the thread it waits for the end of, */
	unsigned calleeSerial;                      /* and which thread that was */
	char started, dying;
} Thread;

enum { EASE_LINEAR, EASE_IN, EASE_OUT, EASE_INOUT, EASE_FUNCTION };
typedef struct Tween { int piece, axis, turn, from, start, ticks, ease, fn; double delta; } Tween;

enum { K_FAILED, K_RUNS, K_STOPPED };           /* failed: or not run yet. stopped: it ran, and is off until its file is loaded again */
/* A unit's fields as a script reads them, on self and on every other unit alike; and the function
   that changes one, where there is one. */
enum { FD_ID, FD_INFO, FD_NAME, FD_TITLE, FD_OWNER, FD_MINE, FD_HEALTH, FD_MAXHEALTH, FD_PROGRESS, FD_KILLS, FD_X, FD_Y, FD_Z, FD_VX, FD_VY, FD_VZ,
       FD_HEADING, FD_LAYER, FD_ORDER, FD_HOST, FD_HARDPOINT, FD_ROLE, FD_WEAPONS, FD_BUILDING, FD_BUILDPROGRESS, FD_ON, FD_ARMORED, FD_BUSY,
       FD_BUILDSTANCE, FD_YARDOPEN, FD_BUGGEROFF, FD_FIRESTATE, FD_MOVESTATE, FD_QUEUE, FD_MENU, FD_LONGESTRELOAD, FD_METALMAKE, FD_METALUSE,
       FD_ENERGYMAKE, FD_ENERGYUSE, FD_COUNT };
static const struct Field { const char *name, *set; } FIELDS[FD_COUNT] = {
	{ "id", 0 }, { "info", 0 }, { "name", 0 }, { "title", 0 }, { "owner", 0 }, { "mine", 0 }, { "health", 0 }, { "maxHealth", 0 }, { "progress", 0 },
	{ "kills", 0 }, { "x", 0 }, { "y", 0 }, { "z", 0 }, { "vx", 0 }, { "vy", 0 }, { "vz", 0 }, { "heading", 0 }, { "layer", 0 }, { "order", 0 },
	{ "host", 0 }, { "hardpoint", 0 }, { "role", 0 }, { "weapons", 0 }, { "building", 0 }, { "buildProgress", 0 }, { "on", "SetOn" },
	{ "armored", "SetArmored" }, { "busy", "SetBusy" }, { "buildStance", "SetBuildStance" }, { "yardOpen", "SetYardOpen" },
	{ "buggerOff", "SetBuggerOff" }, { "fireState", 0 }, { "moveState", 0 }, { "queue", 0 }, { "menu", "SetMenu" }, { "longestReload", 0 },
	{ "metalMake", 0 }, { "metalUse", 0 }, { "energyMake", 0 }, { "energyUse", 0 } };

/* What each thing a hardpoint can hold fills in, and what of it a script may say otherwise: only what
   is tested. takes: 0 it names no types, 1 it may, 2 it must. */
static const struct Holds { const char *name, *commands; char takes, fights, mayFights, targetable, mayTargetable, mayRepair, away; } HOLDS[] = {
	{ "", "", 0, 0, 0, 0, 0, 0, 0 },
	{ "build", "game", 1, 0, 0, 0, 0, 0, 0 },
	{ "extension", "game", 2, 1, 0, 0, 1, 0, 0 },
	{ "drone", "script", 2, 0, 1, 1, 1, 1, 1 },
	{ "aircraft", "game", 0, 0, 0, 0, 0, 1, 0 },
	{ "passenger", "game", 1, 0, 1, 0, 0, 0, 0 } };
enum { HOLDS_COUNT = sizeof HOLDS / sizeof HOLDS[0] };

/* A piece with a use: what it holds, the unit types it takes (none: any) and its settings. bar: 1
   shown, 0 hidden, -1 not said. range: of the drones built there, -1 as far as their weapon reaches. */
typedef struct Hardpoint { int piece, holds, acceptCount, range, stay, fights, targetable, bar, repairs; char name[32]; char accepts[UG_ACCEPTS][32]; } Hardpoint;
/* script.forms: a name, the unit whose file is the form, and how long the change to it takes. runs:
   the game has that unit run this script. */
typedef struct Form { char name[32], unit[32]; double seconds; int runs; } Form;
typedef struct Mounted { int id; char name[32]; } Mounted;      /* the finished extension on a hardpoint, and its type */
/* What the script set for one unit of its pieces, over the hardpoint's own: 1, 0, or -1 for nothing. */
typedef struct Said { int id, since; signed char targetable, bar; } Said;
typedef struct Landed { int id, piece, made; char name[32]; } Landed;           /* on the unit; made: it was begun there */
typedef struct Frame { int id, piece; char name[32]; double done; } Frame;      /* under construction on the unit, and how far it was, 0 to 1 */

/* Beside UG_ASKS_*, for the host alone: the script has a callback for the units that come and go on
   its unit, for its builds, or for its orders, which are then watched each tick. */
enum { HAS_PADS = 1 << 16, HAS_BAYS = 1 << 17, HAS_ORDERS = 1 << 18, ASKS_GAME = (1 << 16) - 1 };

typedef struct Kind
{
	char name[32];
	int number, state, errors;
	int env, script, meta;                      /* its globals, its table, its units' metatable */
	int pieces;                                 /* name -> piece, and number + 1 -> piece */
	int pieceCount;
	int asks;                                   /* UG_ASKS_* and HAS_*: what of them the script has */
	Hardpoint *hard;                            /* script.hardpoints, in the order of the model's pieces */
	int hardCount;
	Form *forms;                                /* script.forms, by name */
	int formCount;
	int holders;                                /* unit types that run it: its own, and its forms' */
	char **pieceNames;
	void *data;                                 /* its file, until it is run */
	size_t size;
	struct UgUnit *units;
} Kind;

struct UgUnit
{
	Kind *kind;
	void *unit;
	int id, self;
	int ticks;                                  /* of this unit: script time */
	int entered, gone;
	int shots[UG_WEAPONS];                      /* fired by each weapon: the pieces it fires from take turns */
	int sprays;                                 /* and those of the nano spray */
	int windy, wind;                            /* the engine gave it the wind's heading, and this one */
	int loaded;                                 /* out of a saved game: script:Loaded is owed at its next tick */
	int mine;                                   /* as self.mine says */
	Landed *landed;                             /* the units on it at its last tick; MAX_CARRIED of them, NULL before the first */
	int landedCount;
	int offered[UG_OFFERED];                    /* the units the engine last gave it to carry */
	Frame *building;                            /* the units under construction on it at its last tick; UG_JOBS of them, NULL before the first */
	int buildingCount;
	Mounted *mounted;                           /* a slot a hardpoint of its kind, at its last tick; NULL before the first */
	int mountedQuiet;                           /* out of a saved game: what it finds on its hardpoints first is told to no one */
	Said said[UG_HARDPOINTS];
	int saidCount;
	int hardHas[UG_HARDPOINTS];                 /* what was on each at its last tick, finished or not */
	UgOrder order;                              /* its order at its last tick, for OrderChanged */
	int hasOrder, orderSeen;                    /* it had one; the first look tells no one */
	UgMenuValue *menu;                          /* what self:SetMenu set; UG_MENU of them, NULL before the first */
	int menuCount;
	int sendFrom, sends;                        /* messages and shared values sent since that tick of its own */
	Thread threads[UG_THREADS];
	int threadCount, threadTop;                 /* no slot from threadTop on was ever used */
	Tween *tweens;
	int tweenCount, tweenRoom;
	struct UgUnit *next, *prev;
};

typedef struct Piece { int kind, index; } Piece;
/* Another unit, as a script holds it. gone: it was told of as it left the game, with its type's name and how far it was built. */
typedef struct Other { int id, gone; double progress; char name[32]; } Other;
typedef struct Player { int id; } Player;       /* a player, by its number from 1 */
typedef struct Proxy { int id; } Proxy;         /* player.shared of a player's number, or unit.menu of a unit's */

static int HardAt(const Kind *k, int piece);
static int UnitGiven(lua_State *L, int i, const UgUnit *u);
static int PushField(lua_State *L, UgUnit *u, int id, int f);

static const UgGame *G;
static lua_State *s_L;                          /* the state; and the one running now, a thread's or it */
static lua_State *s_cur;
static UgUnit *s_unit;                          /* whose script runs now */
static Thread *s_thread;                        /* and in which thread, if in one */
static Kind *s_loading;                         /* whose file runs now */
static int s_loadScript, s_loadEnv;             /* what it gave Game.UnitScript; its globals */
static Kind *s_kinds[MAX_KINDS];
static int s_kindCount, s_unitCount, s_threadCount;
static LcGuard s_guard;                         /* core.h: the scripts' memory, time, depth and lines */
static int s_owned;                             /* in the registry: the units' threads, which no script resumes */
static const LcFpu *s_fpu;                      /* the game's settings, kept by the protected call in progress */
static int s_easing;                            /* a timed move's own curve is being asked */
static int s_including;                         /* files that include the one being read */
static int s_selves, s_methods, s_pieceMeta, s_otherMeta, s_xpcall;  /* in the registry */
static int s_fields;                            /* a unit's field by its name -> FD_*, from 1 */
static int s_playerMeta, s_sharedMeta, s_menuMeta;
static int s_listMeta, s_shared;                /* a list of units the host made; the players' shared values */
static int s_weaponMeta, s_weaponInfos, s_unitInfos;    /* of every unit's weapon tables; the weapons' and the unit types' facts by name */
static int s_weaponOf;                          /* weapon table -> the number of its unit (weak keys) */
static int s_sharedCount[LC_MAX_PLAYERS];
static UgUnit *s_byId[UG_UNIT_IDS];             /* a unit by its number in the game */
static UgError s_errors[MAX_ERRORS];
static int s_errorCount, s_errorNext;
static char s_news[MAX_NEWS][200];
static int s_newsCount;
static double s_ms, s_msWindow, s_windowAt, s_msPerTick;

/* ---------------------------------------------------------------------------------- small help */

static void Log(const char *format, ...)
{
	char line[1024];
	va_list args;
	va_start(args, format);
	_vsnprintf(line, sizeof line - 1, format, args);
	va_end(args);
	line[sizeof line - 1] = 0;
	G->log(line);
}

static void Copy(char *to, size_t size, const char *from)
{
	strncpy(to, from ? from : "", size - 1);
	to[size - 1] = 0;
}

static double Milliseconds(void)
{
	static LARGE_INTEGER freq;
	LARGE_INTEGER t;
	if (!freq.QuadPart) QueryPerformanceFrequency(&freq);
	QueryPerformanceCounter(&t);
	return (double)t.QuadPart * 1000.0 / (double)freq.QuadPart;
}

/* An error of a kind's script: said once in the log and to the player, then counted. A kind with
   BROKEN_AT errors is said to be broken, and no error with a new text is said after that: a script
   whose every error differs would fill the log. */
static void Report(Kind *k, const char *text)
{
	const char *name = k ? k->name : "";
	const char *end = strchr(text, '\n');
	const size_t first = end ? (size_t)(end - text) : strlen(text);
	UgError *e;
	int i;
	if (k && ++k->errors == BROKEN_AT)
		Log("[Units] %s: %d errors in this game; its script is broken, and its new errors are no longer listed", name, BROKEN_AT);
	for (i = 0; i < s_errorCount; i++)
	{
		e = &s_errors[i];
		if (!strcmp(e->kind, name) && !strncmp(e->text, text, first) && (e->text[first] == '\n' || !e->text[first]))
		{
			e->count++;
			e->at = G->gameTime();
			return;
		}
	}
	if (k && k->errors > BROKEN_AT) return;
	e = &s_errors[s_errorNext];
	s_errorNext = (s_errorNext + 1) % MAX_ERRORS;
	if (s_errorCount < MAX_ERRORS) s_errorCount++;
	Copy(e->kind, sizeof e->kind, name);
	Copy(e->text, sizeof e->text, text);
	e->count = 1;
	e->at = G->gameTime();
	Log("[Units] %s: %s", name, text);
	if (s_newsCount < MAX_NEWS)
	{
		_snprintf(s_news[s_newsCount], sizeof s_news[0] - 1, "%s: %.*s", name, (int)first, text);
		s_news[s_newsCount++][sizeof s_news[0] - 1] = 0;
	}
}

/* What reaches the engine's own code runs with the game's rounding, as when a COB script asks it:
   an explosion's debris must fly the same. Lua's is put back after. Outside every call into Lua the
   game's is there already. */
#define GAME(call) do { if (s_fpu) { LcFpu lua_; LcFpuLeave(s_fpu); call; LcFpuEnter(&lua_); } else { call; } } while (0)

/* ---------------------------------------------------------------------------------- guards */

/* Only for an error outside every protected call, after which Lua ends the process. */
static int Panic(lua_State *L)
{
	Log("[Units] Lua gave up: %s", lua_tostring(L, -1));
	return 0;
}

/* A call may run BUDGET instructions (core.h). Before each call into Lua, and again when one made
   from inside it has returned. */
static void Arm(lua_State *L) { LcArm(L, BUDGET); }

/* Everything the game asks of the host runs as the body of one protected call, on the state that
   runs now: nothing it does to Lua can end the process, and what fails is an error of `k`. */
static int Protected(lua_CFunction body, void *with, Kind *k)
{
	lua_State *L = s_cur;
	const int top = lua_gettop(L);
	const double start = Milliseconds();
	const LcFpu *const outer = s_fpu;
	LcFpu fpu;
	int bad, held;
	LcFpuEnter(&fpu);
	s_fpu = &fpu;
	LcEnter(&s_guard, &fpu);
	bad = lua_cpcall(L, body, with);
	LcLeave(&s_guard);
	held = !s_guard.calls && s_guard.over == LC_OVER_CLOCK;
	if (!s_guard.calls) s_easing = 0;           /* a call that failed for memory may have left it set */
	if (s_guard.calls) Arm(L);                  /* the call this one was made from goes on */
	else LcDisarm(L);
	if (bad)
	{
		const char *why = lua_tostring(L, -1);
		Report(k, why ? why : "an error that is not a text");
	}
	lua_settop(L, top);
	if (held && k && k->state == K_RUNS)
	{   /* inside its count of instructions and a second all the same: the next call would be another */
		k->state = K_STOPPED;
		Report(k, "one call held the game for over a second; the script is off, and its units stand as they are until it is loaded again");
	}
	if (!s_guard.calls && s_guard.refused)
	{   /* the scripts' memory was full: what the failed call left is let go now */
		s_guard.refused = 0;
		lua_gc(L, LUA_GCCOLLECT, 0);
	}
	s_fpu = outer;
	LcFpuLeave(&fpu);
	if (!s_guard.calls) s_ms += Milliseconds() - start;
	return !bad;
}

/* A body that runs the unit's script: the unit may leave the game in it, and is freed only once
   the last of them has returned (Left). */
static int Enter(UgUnit *u, lua_CFunction body, void *with)
{
	int ok;
	u->entered++;
	ok = Protected(body, with, u->kind);
	u->entered--;
	return ok;
}

/* Its script can be asked: the unit is there, and its file runs. */
static int Runs(const UgUnit *u) { return u && s_L && !u->gone && u->kind->state == K_RUNS; }

/* The function under its nargs arguments, called at once for u. 0, and nothing left, if it failed. */
static int CallNow(lua_State *L, UgUnit *u, Kind *k, int nargs, int nresults)
{
	UgUnit *const outerUnit = s_unit;
	Thread *const outerThread = s_thread;
	const int base = lua_gettop(L) - nargs;
	int bad;
	lua_pushcfunction(L, LcTraceback);
	lua_insert(L, base);
	s_unit = u;
	s_thread = NULL;
	Arm(L);
	bad = lua_pcall(L, nargs, nresults, base);
	s_unit = outerUnit;
	s_thread = outerThread;
	lua_remove(L, base);
	if (bad)
	{
		const char *why = lua_tostring(L, -1);
		Report(k, why ? why : "an error that is not a text");
		lua_pop(L, 1);
	}
	return !bad;
}

/* ---------------------------------------------------------------------------------- arguments */

static UgUnit *Self(lua_State *L)
{
	UgUnit *u = NULL;
	if (lua_istable(L, 1))
	{
		lua_rawgeti(L, LUA_REGISTRYINDEX, s_selves);
		lua_pushvalue(L, 1);
		lua_rawget(L, -2);
		u = (UgUnit *)lua_touserdata(L, -1);
		if (lua_isboolean(L, -1)) luaL_error(L, "this unit is gone");
		lua_pop(L, 2);
	}
	if (!u) luaL_error(L, "call it on the unit, as self:Name(...)");
	if (u != s_unit || u->gone) luaL_error(L, "a script acts on its own unit, in that unit's calls and threads");
	return u;
}

static Thread *Here(lua_State *L, const char *what)
{
	if (!s_thread) luaL_error(L, "%s works in a thread: this call must answer at once", what);
	if (s_thread->co != L) luaL_error(L, "%s works in a unit's thread, not in a coroutine of your own", what);
	return s_thread;
}

/* The thread that is about to wait. Said before its state changes: a wait under a C function, as
   in string.gsub's or table.sort's function, cannot leave the thread, and the script may catch
   that error and run on. */
static Thread *Waiter(lua_State *L, const char *what)
{
	Thread *t = Here(L, what);
	if (!lua_isyieldable(L)) luaL_error(L, "%s cannot wait inside a function that string.gsub, table.sort or the like calls", what);
	return t;
}

static double Number(lua_State *L, int i)
{
	const double v = luaL_checknumber(L, i);
	if (v != v || v - v != 0) luaL_argerror(L, i, "not a finite number");
	return v;
}

/* Whether the value at i has the metatable the registry holds under `meta`. */
static int HasMeta(lua_State *L, int i, int meta)
{
	int is;
	if (!lua_getmetatable(L, i)) return 0;
	lua_rawgeti(L, LUA_REGISTRYINDEX, meta);
	is = lua_rawequal(L, -1, -2);
	lua_pop(L, 2);
	return is;
}

static int IsPiece(lua_State *L, int i) { return lua_type(L, i) == LUA_TUSERDATA && HasMeta(L, i, s_pieceMeta); }

/* A unit as the script of `u` holds it: its own table when it is u itself, so that a unit it is
   given can be compared with self; for any other a value of its own kind that holds the unit's
   number. Two for one unit are equal. */
static void PushUnit(lua_State *L, const UgUnit *u, int id)
{
	Other *o;
	if (u && id == u->id && u->self != LUA_NOREF) { lua_rawgeti(L, LUA_REGISTRYINDEX, u->self); return; }
	o = (Other *)lua_newuserdata(L, sizeof *o);
	memset(o, 0, sizeof *o);
	o->id = id;
	lua_rawgeti(L, LUA_REGISTRYINDEX, s_otherMeta);
	lua_setmetatable(L, -2);
}

/* One that has just left the game: what a script can still ask is its number, its type and how far it was built. */
static void PushGone(lua_State *L, int id, const char *name, double progress)
{
	Other *o;
	PushUnit(L, NULL, id);
	o = (Other *)lua_touserdata(L, -1);
	o->gone = 1;
	o->progress = progress;
	Copy(o->name, sizeof o->name, name);
}

static int IsOther(lua_State *L, int i) { return lua_type(L, i) == LUA_TUSERDATA && HasMeta(L, i, s_otherMeta); }

static int OtherOf(lua_State *L, int i, const UgUnit *u)
{
	const int id = UnitGiven(L, i, u);
	if (!id) luaL_argerror(L, i, "a unit is expected");
	return id;
}

static int PieceOf(lua_State *L, int i, const UgUnit *u)
{
	const Piece *p;
	if (!IsPiece(L, i)) luaL_argerror(L, i, "a piece from Game.Pieces is expected");
	p = (const Piece *)lua_touserdata(L, i);
	if (p->kind != u->kind->number) luaL_argerror(L, i, "this piece is another unit kind's");
	return p->index;
}

/* The number of the piece at i, of a model of this kind; -1 for anything else. */
static int OwnPiece(lua_State *L, int i, const Kind *k)
{
	const Piece *p = IsPiece(L, i) ? (const Piece *)lua_touserdata(L, i) : NULL;
	return p && p->kind == k->number ? p->index : -1;
}

/* The piece of that number, as a script has it; nil for a number the model has not. */
static void PushPieceAt(lua_State *L, const Kind *k, int index)
{
	if (index < 0 || index >= k->pieceCount) { lua_pushnil(L); return; }
	lua_rawgeti(L, LUA_REGISTRYINDEX, k->pieces);
	lua_rawgeti(L, -1, index + 1);
	lua_remove(L, -2);
}

static int Axis(lua_State *L, int i)
{
	const char *a = luaL_checkstring(L, i);
	if (a[0] && !a[1])
		switch (a[0])
		{
		case 'x': case 'X': return 0;
		case 'y': case 'Y': return 1;
		case 'z': case 'Z': return 2;
		}
	return luaL_argerror(L, i, "an axis is \"x\", \"y\" or \"z\"");
}

/* Degrees and a .bos's distances in the engine's numbers, cut towards 0 as a script compiler cuts
   them: <13> is 2366, not 2367. The nudge keeps a number that is whole but for the arithmetic's last
   bit, as [-2.4] is, and an angle the engine gave, whole. */
static int Whole(double v) { return (int)(v < 0 ? v - 1e-6 : v + 1e-6); }
static int Turns(double degrees) { return Whole(fmod(degrees, 360.0) * ANGLE); }
static double Degrees(int turns)
{
	const int t = turns & 0xFFFF;
	return (t >= 0x8000 ? t - 0x10000 : t) / ANGLE;
}
static int Distance(lua_State *L, int i)
{
	const double v = Number(L, i);
	if (v < -REACH || v > REACH) luaL_argerror(L, i, "too far: 13000 at most");
	return Whole(v * LINEAR);
}
static int Speed(lua_State *L, int i, int turn, int signedToo)
{
	const double v = Number(L, i), most = turn ? FAST : REACH;
	if (v < 0 && !signedToo) luaL_argerror(L, i, "a speed is 0 or more");
	if (v < -most || v > most) luaL_argerror(L, i, "too fast");
	return Whole(v * (turn ? ANGLE : LINEAR));
}

/* ---------------------------------------------------------------------------------- threads */

static void Unref(int *ref)
{
	if (*ref != LUA_NOREF) luaL_unref(s_L, LUA_REGISTRYINDEX, *ref);
	*ref = LUA_NOREF;
}

static void FreeThread(UgUnit *u, Thread *t)
{
	Unref(&t->ref);
	Unref(&t->tags);
	memset(t, 0, sizeof *t);
	t->ref = t->tags = LUA_NOREF;
	u->threadCount--;
	s_threadCount--;
}

/* A thread that runs now, here or further up, ends when it next waits or returns. */
static void Kill(UgUnit *u, Thread *t)
{
	if (t->state == T_FREE) return;
	if (t->state == T_RUNNING) t->dying = 1;
	else FreeThread(u, t);
}

static void KillAll(UgUnit *u)
{
	int i;
	for (i = 0; i < u->threadTop; i++) Kill(u, &u->threads[i]);
}

/* A thread of u for the function and nargs arguments on L's top, which it takes. The coroutine is
   left on L; NULL, and nothing left, when the unit has UG_THREADS. Its body is xpcall itself, so an
   error inside is caught with its traceback where it happened. */
static unsigned s_serial;

static Thread *NewThread(lua_State *L, UgUnit *u, int nargs)
{
	Thread *t = NULL;
	lua_State *co;
	int i;
	for (i = 0; i < UG_THREADS && !t; i++)
		if (u->threads[i].state == T_FREE) t = &u->threads[i];
	if (!t)
	{
		lua_pop(L, nargs + 1);
		return NULL;
	}
	co = lua_newthread(L);                      /* fn args.. co */
	lua_insert(L, -(nargs + 2));                /* co fn args.. */
	lua_rawgeti(L, LUA_REGISTRYINDEX, s_xpcall);
	lua_insert(L, -(nargs + 2));                /* co xpcall fn args.. */
	lua_pushcfunction(L, LcTraceback);
	lua_insert(L, -(nargs + 1));                /* co xpcall fn handler args.. */
	lua_xmove(L, co, nargs + 3);
	lua_rawgeti(L, LUA_REGISTRYINDEX, s_owned);
	lua_pushvalue(L, -2);
	lua_pushboolean(L, 1);
	lua_rawset(L, -3);
	lua_pop(L, 1);
	lua_pushvalue(L, -1);
	t->ref = luaL_ref(L, LUA_REGISTRYINDEX);    /* the last that can fail for memory: the slot is taken after it */
	t->tags = LUA_NOREF;
	t->co = co;
	t->state = T_READY;
	t->callback = 0;
	t->serial = ++s_serial;
	t->started = t->dying = 0;
	if (t - u->threads >= u->threadTop) u->threadTop = (int)(t - u->threads) + 1;
	u->threadCount++;
	s_threadCount++;
	return t;
}

static int Truthy(lua_State *L, int i)
{
	if (lua_type(L, i) == LUA_TNUMBER) return lua_tonumber(L, i) != 0;     /* a ported `return 0` */
	return lua_toboolean(L, i);
}

/* Runs the thread until it waits, returns or fails. In a protected call only. */
static void Resume(UgUnit *u, Thread *t)
{
	lua_State *const co = t->co, *const outerCur = s_cur;
	UgUnit *const outerUnit = s_unit;
	Thread *const outerThread = s_thread;
	const int nargs = t->started ? 0 : lua_gettop(co) - 1;
	int status, ok, value = 0;
	char why[sizeof s_errors[0].text];

	/* Only the host runs a unit's thread (coroutine.resume refuses one): it is as it was left. */
	if (lua_status(co) != (t->started ? LUA_YIELD : 0) || (!t->started && nargs < 2))
	{
		Kind *const k = u->kind;
		FreeThread(u, t);
		Report(k, "a thread was run from outside the game and is ended");
		return;
	}
	t->started = 1;
	t->state = T_RUNNING;
	s_cur = co;
	s_unit = u;
	s_thread = t;
	u->entered++;
	Arm(co);
	status = lua_resume(co, nargs);
	u->entered--;
	s_cur = outerCur;
	s_unit = outerUnit;
	s_thread = outerThread;
	if (status == LUA_YIELD)
	{
		if (t->dying) FreeThread(u, t);
		else if (t->state == T_RUNNING)
		{   /* it yielded by a way that is not ours: on at the next tick */
			t->state = T_SLEEP;
			t->wake = u->ticks + 1;
		}
		return;
	}
	ok = status == 0 && lua_toboolean(co, 1);
	why[0] = 0;
	if (ok) value = lua_gettop(co) >= 2 && Truthy(co, 2);
	else Copy(why, sizeof why, lua_tostring(co, -1) ? lua_tostring(co, -1) : "an error that is not a text");
	{
		const unsigned callback = t->dying ? 0 : t->callback;
		Kind *const k = u->kind;
		FreeThread(u, t);
		if (!ok) Report(k, why);
		if (callback) GAME(G->answer(u->unit, callback, ok ? value : 0));
	}
}

/* ---------------------------------------------------------------------------------- timed moves */

static int TweenOn(const UgUnit *u, int piece, int axis, int turn)
{
	int i;
	for (i = 0; i < u->tweenCount; i++)
		if (u->tweens[i].piece == piece && u->tweens[i].turn == turn && (axis < 0 || u->tweens[i].axis == axis)) return 1;
	return 0;
}

static void DropTween(UgUnit *u, int i)
{
	if (u->tweens[i].ease == EASE_FUNCTION) Unref(&u->tweens[i].fn);
	u->tweens[i] = u->tweens[--u->tweenCount];
}

static void DropTweens(UgUnit *u, int piece, int axis, int turn)
{
	int i;
	for (i = u->tweenCount - 1; i >= 0; i--)
		if (piece < 0 || (u->tweens[i].piece == piece && u->tweens[i].axis == axis && u->tweens[i].turn == turn)) DropTween(u, i);
}

static int Busy(const UgUnit *u, int piece, int axis, int turn)
{
	int a;
	if (TweenOn(u, piece, axis, turn)) return 1;
	for (a = axis < 0 ? 0 : axis; a <= (axis < 0 ? 2 : axis); a++)
		if (turn ? G->turning(u->unit, piece, a) : G->moving(u->unit, piece, a)) return 1;
	return 0;
}

/* A move's value from its curve: two far ends are further apart than an int holds, and a curve of
   the script's own may give anything. */
static int Near(double v) { return v >= 2147483647.0 ? 2147483647 : v <= -2147483647.0 ? -2147483647 : (int)v; }

/* Where each timed move is at this tick; the last tick puts the piece on its target exactly. */
static void StepTweens(lua_State *L, UgUnit *u)
{
	int i;
	for (i = u->tweenCount - 1; i >= 0; i--)
	{
		Tween *w = &u->tweens[i];
		const int gone = u->ticks - w->start;
		double f = gone >= w->ticks ? 1.0 : (double)gone / w->ticks;
		int value, number;
		if (f < 1.0)
			switch (w->ease)
			{
			case EASE_IN: f = f * f; break;
			case EASE_OUT: f = 1 - (1 - f) * (1 - f); break;
			case EASE_INOUT: f = f * f * (3 - 2 * f); break;
			case EASE_FUNCTION:
				lua_rawgeti(L, LUA_REGISTRYINDEX, w->fn);
				lua_pushnumber(L, f);
				s_easing++;
				number = CallNow(L, u, u->kind, 1, 1);
				s_easing--;
				if (u->gone) return;                /* with its timed moves */
				if (number)
				{
					const double g = lua_tonumber(L, -1);
					number = lua_isnumber(L, -1) && g == g && g - g == 0;
					lua_pop(L, 1);
					if (number) f = g;
					else Report(u->kind, "an ease function must give a number; the move goes on evenly");
					if (number) break;
				}
				Unref(&w->fn);
				w->ease = EASE_LINEAR;
				break;
			default: break;
			}
		value = Near(w->from + w->delta * f);
		if (w->turn) G->turn(u->unit, w->piece, w->axis, value, 0, 1);
		else G->move(u->unit, w->piece, w->axis, value, 0, 1);
		if (gone >= w->ticks) DropTween(u, i);
	}
}

/* ---------------------------------------------------------------------------------- self: pieces */

/* self:Turn(piece, axis, degrees [, speed | { time =, ease = }]) and self:Move, the same with a distance */
static UgUnit *Poser(lua_State *L)
{
	if (s_easing) luaL_error(L, "an ease function only gives a number: it cannot move pieces");
	return Self(L);
}

static int Pose(lua_State *L, int turn)
{
	UgUnit *u = Poser(L);
	const int piece = PieceOf(L, 2, u), axis = Axis(L, 3);
	const int target = turn ? Turns(Number(L, 4)) : Distance(L, 4);
	if (lua_istable(L, 5))
	{
		Tween w;
		double seconds;
		lua_getfield(L, 5, "time");
		if (!lua_isnumber(L, -1)) return luaL_argerror(L, 5, "time, in seconds, is expected");
		seconds = lua_tonumber(L, -1);
		if (!(seconds >= 0 && seconds <= 3600)) return luaL_argerror(L, 5, "time is 0 to 3600 seconds");
		lua_pop(L, 1);
		w.piece = piece; w.axis = axis; w.turn = turn;
		w.from = turn ? G->angle(u->unit, piece, axis) & 0xFFFF : G->offset(u->unit, piece, axis);
		w.delta = turn ? (((target - w.from) + 0x8000) & 0xFFFF) - 0x8000 : (double)target - w.from;   /* a turn: the short way */
		w.start = u->ticks;
		w.ticks = (int)(seconds * TICKS + 0.5);
		w.ease = EASE_LINEAR;
		w.fn = LUA_NOREF;
		lua_getfield(L, 5, "ease");
		if (lua_isfunction(L, -1)) w.ease = EASE_FUNCTION;
		else if (!lua_isnil(L, -1))
		{
			static const char *const names[] = { "linear", "in", "out", "inout", NULL };
			w.ease = luaL_checkoption(L, -1, NULL, names);
		}
		DropTweens(u, piece, axis, turn);
		if (w.ticks > 0)
		{
			if (u->tweenCount == MAX_TWEENS) return luaL_error(L, "a unit can have %d timed moves at once", MAX_TWEENS);
			if (u->tweenCount == u->tweenRoom)
			{
				const int room = u->tweenRoom ? u->tweenRoom * 2 : 8;
				Tween *more = (Tween *)realloc(u->tweens, room * sizeof(Tween));
				if (!more) return luaL_error(L, "not enough memory");
				u->tweens = more;
				u->tweenRoom = room;
			}
			if (w.ease == EASE_FUNCTION) w.fn = luaL_ref(L, LUA_REGISTRYINDEX);
			u->tweens[u->tweenCount++] = w;
			/* whatever moved it before stops where it is */
			if (turn) G->turn(u->unit, piece, axis, w.from, 0, 1);
			else G->move(u->unit, piece, axis, w.from, 0, 1);
			return 0;
		}
	}
	else if (!lua_isnoneornil(L, 5))
	{
		const int speed = Speed(L, 5, turn, 0);
		DropTweens(u, piece, axis, turn);
		if (turn) G->turn(u->unit, piece, axis, target, speed, 0);
		else G->move(u->unit, piece, axis, target, speed, 0);
		return 0;
	}
	DropTweens(u, piece, axis, turn);
	if (turn) G->turn(u->unit, piece, axis, target, 0, 1);
	else G->move(u->unit, piece, axis, target, 0, 1);
	return 0;
}
static int U_Turn(lua_State *L) { return Pose(L, 1); }
static int U_Move(lua_State *L) { return Pose(L, 0); }

static int U_Spin(lua_State *L)
{
	UgUnit *u = Poser(L);
	const int piece = PieceOf(L, 2, u), axis = Axis(L, 3), speed = Speed(L, 4, 1, 1);
	const int acceleration = lua_isnoneornil(L, 5) ? 0 : abs(Speed(L, 5, 1, 1));
	DropTweens(u, piece, axis, 1);
	G->spin(u->unit, piece, axis, speed, acceleration);
	return 0;
}

static int U_StopSpin(lua_State *L)
{
	UgUnit *u = Poser(L);
	const int piece = PieceOf(L, 2, u), axis = Axis(L, 3);
	const int deceleration = lua_isnoneornil(L, 4) ? 0 : abs(Speed(L, 4, 1, 1));
	DropTweens(u, piece, axis, 1);
	G->stopSpin(u->unit, piece, axis, deceleration);
	return 0;
}

static int Flag(lua_State *L, int flag, int on)
{
	UgUnit *u = Self(L);
	G->setFlag(u->unit, PieceOf(L, 2, u), flag, on);
	return 0;
}
static int U_Show(lua_State *L) { return Flag(L, UG_SHOWN, 1); }
static int U_Hide(lua_State *L) { return Flag(L, UG_SHOWN, 0); }
static int U_Cache(lua_State *L) { return Flag(L, UG_CACHED, 1); }
static int U_DontCache(lua_State *L) { return Flag(L, UG_CACHED, 0); }
static int U_Shade(lua_State *L) { return Flag(L, UG_SHADED, 1); }
static int U_DontShade(lua_State *L) { return Flag(L, UG_SHADED, 0); }

/* self:WaitTurn(piece [, axis]): always to the next tick at least, as COB's wait-for-turn */
static int Wait(lua_State *L, int turn)
{
	UgUnit *u = Self(L);
	Thread *t = Waiter(L, turn ? "WaitTurn" : "WaitMove");
	const int piece = PieceOf(L, 2, u), axis = lua_isnoneornil(L, 3) ? -1 : Axis(L, 3);
	const int yielded = lua_yield(L, 0);        /* fails where it cannot: the thread is said to wait only once it does */
	t->piece = piece;
	t->axis = axis;
	t->state = turn ? T_TURN : T_MOVE;
	return yielded;
}
static int U_WaitTurn(lua_State *L) { return Wait(L, 1); }
static int U_WaitMove(lua_State *L) { return Wait(L, 0); }

static int IsBusy(lua_State *L, int turn)
{
	UgUnit *u = Self(L);
	const int piece = PieceOf(L, 2, u);
	lua_pushboolean(L, Busy(u, piece, lua_isnoneornil(L, 3) ? -1 : Axis(L, 3), turn));
	return 1;
}
static int U_IsTurning(lua_State *L) { return IsBusy(L, 1); }
static int U_IsMoving(lua_State *L) { return IsBusy(L, 0); }

static int U_PiecePosition(lua_State *L)
{
	UgUnit *u = Self(L);
	double at[3];
	const int piece = PieceOf(L, 2, u);
	int known;
	GAME(known = G->piecePosition(u->unit, piece, at));
	if (!known) return 0;
	lua_pushnumber(L, at[0]);
	lua_pushnumber(L, at[1]);
	lua_pushnumber(L, at[2]);
	return 3;
}

static int U_PieceAngle(lua_State *L)
{
	UgUnit *u = Self(L);
	const int piece = PieceOf(L, 2, u);
	lua_pushnumber(L, Degrees(G->angle(u->unit, piece, Axis(L, 3))));
	return 1;
}

/* self:PieceOffset(piece, axis): how far the piece is from where the model has it, in what Move takes */
static int U_PieceOffset(lua_State *L)
{
	UgUnit *u = Self(L);
	const int piece = PieceOf(L, 2, u);
	lua_pushnumber(L, G->offset(u->unit, piece, Axis(L, 3)) / LINEAR);
	return 1;
}

/* self:Explode(piece, how): how is a word, or a list of them, with bitmap = 1 to 5 for the debris's look */
static int U_Explode(lua_State *L)
{
	static const char *const words[] = { "shatter", "explode", "fall", "smoke", "fire", "bitmap", NULL };
	UgUnit *u = Self(L);
	const int piece = PieceOf(L, 2, u);
	int flags = 0;
	if (lua_istable(L, 3))
	{
		const int n = (int)lua_objlen(L, 3);
		int i;
		for (i = 1; i <= n; i++)
		{
			lua_rawgeti(L, 3, i);
			flags |= 1 << luaL_checkoption(L, -1, NULL, words);
			lua_pop(L, 1);
		}
		lua_getfield(L, 3, "bitmap");
		if (!lua_isnil(L, -1))
		{
			const int b = (int)luaL_checkinteger(L, -1);
			if (b < 1 || b > 5) return luaL_argerror(L, 3, "bitmap is 1 to 5");
			flags |= 0x100 << (b - 1);
		}
		lua_pop(L, 1);
	}
	else flags = 1 << luaL_checkoption(L, 3, NULL, words);
	GAME(G->explode(u->unit, piece, flags));
	return 0;
}

static int U_Emit(lua_State *L)
{
	static const char *const words[] = { "vtol", "thrust", "wake", "wake2", "reversewake", "reversewake2", "smoke", "blacksmoke", "bubbles", NULL };
	static const int types[] = { 0, 1, 2, 3, 4, 5, 257, 258, 259 };
	UgUnit *u = Self(L);
	const int piece = PieceOf(L, 2, u);
	const int type = types[luaL_checkoption(L, 3, NULL, words)];
	GAME(G->emit(u->unit, piece, type));
	return 0;
}

/* A whole number that fits the engine's 32 bits. */
static int Int(lua_State *L, int i)
{
	const double v = Number(L, i);
	if (v < -2147483648.0 || v > 2147483647.0 || v != floor(v)) luaL_argerror(L, i, "a whole number of 32 bits is expected");
	return (int)v;
}
static int OptInt(lua_State *L, int i) { return lua_isnoneornil(L, i) ? 0 : Int(L, i); }

/* A word COB's get is asked with: a number, or the number of a unit or of a piece (UNIT_XZ, PIECE_Y ..) */
static int GetWord(lua_State *L, int i, const UgUnit *u)
{
	if (UnitGiven(L, i, u)) return UnitGiven(L, i, u);
	if (IsPiece(L, i)) return PieceOf(L, i, u);
	return OptInt(L, i);
}

/* self:Get(id [, a, b, c, d]) --> COB's get, in COB's numbers; self:Set(id, value) */
static int U_Get(lua_State *L)
{
	UgUnit *u = Self(L);
	const int id = Int(L, 2), a = GetWord(L, 3, u), b = GetWord(L, 4, u), c = GetWord(L, 5, u), d = GetWord(L, 6, u);
	int v;
	GAME(v = G->get(u->unit, id, a, b, c, d));
	lua_pushinteger(L, v);
	return 1;
}

static int U_Set(lua_State *L)
{
	UgUnit *u = Self(L);
	const int id = Int(L, 2), value = Int(L, 3);
	GAME(G->set(u->unit, id, value));
	return 0;
}

/* What COB's set turns on or off; the same of its get are fields (PushField). */
static int Make(lua_State *L, int id)
{
	UgUnit *u = Self(L);
	int on;
	luaL_checkany(L, 2);
	on = lua_toboolean(L, 2);
	GAME(G->set(u->unit, id, on));
	return 0;
}

static int U_SetOn(lua_State *L) { return Make(L, 1); }
static int U_SetBuildStance(lua_State *L) { return Make(L, 5); }
static int U_SetBusy(lua_State *L) { return Make(L, 6); }
static int U_SetYardOpen(lua_State *L) { return Make(L, 18); }
static int U_SetBuggerOff(lua_State *L) { return Make(L, 19); }
static int U_SetArmored(lua_State *L) { return Make(L, 20); }

/* ---------------------------------------------------------------------------------- self: carrying */

/* A unit the engine has just given this one to carry: the last UG_OFFERED are remembered. */
static void Offer(UgUnit *u, int other)
{
	int i;
	if (other <= 0) return;
	for (i = 0; i < UG_OFFERED; i++) if (u->offered[i] == other) return;
	memmove(u->offered + 1, u->offered, (UG_OFFERED - 1) * sizeof u->offered[0]);
	u->offered[0] = other;
}

/* Set down, a unit is the game's to offer again. */
static void Unoffer(UgUnit *u, int other)
{
	int i;
	for (i = 0; i < UG_OFFERED; i++)
		if (u->offered[i] == other) u->offered[i] = 0;
}

static int No(lua_State *L, const char *why)
{
	lua_pushboolean(L, 0);
	lua_pushstring(L, why);
	return 2;
}

/* What the game did, or false and why. */
static int Done(lua_State *L, int done, char *why, const char *otherwise)
{
	why[UG_WHY - 1] = 0;
	if (!done) return No(L, why[0] ? why : otherwise);
	lua_pushboolean(L, 1);
	return 1;
}


static const char NOT_MINE[] = "another machine decides for this unit";

/* A place on the unit: a piece, or a hardpoint's or a piece's name. */
static int PieceNamed(lua_State *L, int i, const UgUnit *u)
{
	const Kind *k = u->kind;
	const char *name;
	int n;
	if (lua_type(L, i) != LUA_TSTRING) return PieceOf(L, i, u);
	name = lua_tostring(L, i);
	for (n = 0; n < k->hardCount; n++) if (!_stricmp(k->hard[n].name, name)) return k->hard[n].piece;
	for (n = 0; n < k->pieceCount; n++) if (!_stricmp(k->pieceNames[n], name)) return n;
	luaL_argerror(L, i, lua_pushfstring(L, "the unit has no piece \"%s\"", name));
	return -1;
}

static int Takes(const Hardpoint *h, const char *name)
{
	int i;
	for (i = 0; i < h->acceptCount; i++)
		if (!_stricmp(h->accepts[i], name)) return 1;
	return !h->acceptCount;
}

/* Whether nothing is built or carried on the piece, and no drone on its way to it. */
static int PieceIsFree(const UgUnit *u, int piece) { return !G->onPiece(u->unit, piece, 0) && !G->reserved(u->unit, piece); }

/* The unit's own hardpoints of a use: 1 for those units are built on. */
static int BuiltOn(const Hardpoint *h) { return h->holds == UG_HOLDS_BUILD || h->holds == UG_HOLDS_EXTENSION || h->holds == UG_HOLDS_DRONE; }

/* The first free seat for a unit of the type; -1: none. */
static int FreeSeat(const UgUnit *u, const char *name)
{
	int h, is;
	for (h = 0; h < u->kind->hardCount; h++)
	{
		const Hardpoint *s = &u->kind->hard[h];
		if (s->holds != UG_HOLDS_PASSENGER || !Takes(s, name)) continue;
		GAME(is = PieceIsFree(u, s->piece));
		if (is) return s->piece;
	}
	return -1;
}

/* The type's name of a unit the unit's player sees; "" when it is told of none. */
static void TypeName(const UgUnit *u, int id, char name[32])
{
	LcUnit o;
	memset(&o, 0, sizeof o);
	GAME(G->other(u->unit, id == u->id ? 0 : id, &o));
	Copy(name, 32, o.name);
}

static int SamePlayer(const UgUnit *u, int id)
{
	int a, b;
	GAME(a = G->playerOf(u->id));
	GAME(b = G->playerOf(id));
	return id == u->id || (a >= 0 && a == b);
}

/* Whether `other` is a unit that this one built on a piece of its. */
static int BuiltHere(const UgUnit *u, int other)
{
	UgFilter f;
	int is;
	memset(&f, 0, sizeof f);
	f.within = -1;
	f.builtBy = u->id;
	GAME(is = G->passes(u->id, other, &f));
	return is;
}

/* Whether the unit `other` is an extension of u: on a hardpoint that holds them, and built there by u. */
static int IsExtension(const UgUnit *u, int other)
{
	int piece = -1, flies = 0, on, h;
	if (!u->kind->hardCount) return 0;
	GAME(on = G->aboard(u->id, other, &piece, &flies));
	h = on ? HardAt(u->kind, piece) : -1;
	return h >= 0 && u->kind->hard[h].holds == UG_HOLDS_EXTENSION && BuiltHere(u, other);
}

/* self:Attach(unit [, piece, or "hidden"]) --> true, or false and why. With no piece, to the first
   free hardpoint that holds passengers and takes it. A unit the game gave this one to carry, one it
   carries already, or a finished unit of the same player nearby. */
static int U_Attach(lua_State *L)
{
	UgUnit *u = Self(L);
	const int other = OtherOf(L, 2, u), hidden = lua_type(L, 3) == LUA_TSTRING && !strcmp(lua_tostring(L, 3), "hidden");
	int piece = hidden ? -1 : lua_isnoneornil(L, 3) ? -2 : PieceNamed(L, 3, u), i, offered = 0, carrier, made, h;
	char name[32], why[UG_WHY];
	if (!u->mine) return No(L, NOT_MINE);       /* the engine would send it for a unit that is not this machine's (0x48AAC0) */
	if (other == u->id) return No(L, "a unit does not carry itself");
	GAME(carrier = G->carrier(other));
	for (i = 0; i < UG_OFFERED; i++) offered |= u->offered[i] == other;
	if (carrier && carrier != u->id) return No(L, "another unit carries it");
	if (!carrier && !offered)
	{
		UgFilter f;
		int near_, built;
		memset(&f, 0, sizeof f);
		f.near_ = u->id;
		f.within = NEARBY;
		GAME(near_ = G->passes(u->id, other, &f));
		GAME(built = G->built(other));
		if (!near_ || !built) return No(L, "it is no finished unit of your player nearby, and the game has not given it to carry");
	}
	TypeName(u, other, name);
	if (piece == -2)
	{
		piece = FreeSeat(u, name);
		if (piece < 0) return No(L, "no free hardpoint holds it as a passenger");
	}
	h = piece >= 0 ? HardAt(u->kind, piece) : -1;
	if (h >= 0 && BuiltOn(&u->kind->hard[h]) && !BuiltHere(u, other))
		return No(L, lua_pushfstring(L, "the hardpoint %s holds what is built there", u->kind->hard[h].name));
	if (h >= 0 && !Takes(&u->kind->hard[h], name)) return No(L, lua_pushfstring(L, "the hardpoint %s takes no %s", u->kind->hard[h].name, name));
	if (piece >= 0 && !G->hasPiece(u->unit, piece)) return No(L, "the model has no such piece");
	if (piece > 126) return No(L, "a unit is carried on one of the model's first 127 pieces");
	why[0] = 0;
	GAME(made = G->attach(u->unit, other, piece, why));
	why[sizeof why - 1] = 0;
	if (!made) return No(L, why[0] ? why : "there is no such unit any more");
	GAME(carrier = G->carrier(other));          /* the engine's own rules (0x48AAC0) */
	if (carrier != u->id) return No(L, "the game did not take it: a carried unit carries nothing, and a unit that carries is not carried");
	lua_pushboolean(L, 1);
	return 1;
}

/* self:Detach(unit [, x, z]) --> true, or false and why. The unit is set down where its piece holds
   it, or at the point; an aircraft is let go into the air. */
static int U_Detach(lua_State *L)
{
	UgUnit *u = Self(L);
	const int other = OtherOf(L, 2, u), at = !lua_isnoneornil(L, 3) || !lua_isnoneornil(L, 4);
	double xz[2] = { 0, 0 };
	char why[UG_WHY];
	int carrier, done;
	if (at) { xz[0] = Number(L, 3); xz[1] = Number(L, 4); }
	if (!u->mine) return No(L, NOT_MINE);
	Unoffer(u, other);
	GAME(carrier = G->carrier(other));
	if (carrier != u->id) return No(L, "this unit does not carry it");
	if (IsExtension(u, other)) return No(L, "it is an extension: Remove takes it off");
	if (!at && !BuiltHere(u, other))
	{   /* COB's drop-unit */
		GAME(G->drop(u->unit, other));
		GAME(carrier = G->carrier(other));      /* the engine sets a unit down only where it can stand (0x47DB70 at 0x481412) */
		if (carrier == u->id) return No(L, "the ground under it is not free");
		lua_pushboolean(L, 1);
		return 1;
	}
	why[0] = 0;
	GAME(done = G->setDown(u->unit, other, at ? xz : NULL, why));
	return Done(L, done, why, "the ground under it is not free");
}

/* A list of units the host gives is known as one even when it is empty: self:Send to an empty list
   reaches no one, where an empty table of the script's own is the filter that every unit passes. */
static void MarkList(lua_State *L)
{
	lua_rawgeti(L, LUA_REGISTRYINDEX, s_listMeta);
	lua_setmetatable(L, -2);
}

static void PushUnits(lua_State *L, const UgUnit *u, const int *ids, int count)
{
	int i;
	lua_createtable(L, count, 0);
	for (i = 0; i < count; i++)
	{
		PushUnit(L, u, ids[i]);
		lua_rawseti(L, -2, i + 1);
	}
	MarkList(L);
}


/* unit.order: { kind = "MOVE", unit = , x = , y = , z = } */
static void PushOrder(lua_State *L, const UgUnit *u, const UgOrder *o)
{
	lua_createtable(L, 0, 5);
	lua_pushstring(L, o->kind);
	lua_setfield(L, -2, "kind");
	if (o->unit) { PushUnit(L, u, o->unit); lua_setfield(L, -2, "unit"); }
	if (o->x == 0 && o->y == 0 && o->z == 0) return;       /* it has no place: a unit that stands by, a wait */
	lua_pushnumber(L, o->x); lua_setfield(L, -2, "x");
	lua_pushnumber(L, o->y); lua_setfield(L, -2, "y");
	lua_pushnumber(L, o->z); lua_setfield(L, -2, "z");
}

/* ---------------------------------------------------------------------------------- self: how it moves */

/* self:SetSpeedLimit([part]), self:SetTurnLimit([part]), self:SetAltitude([height]) --> true, or
   false and why. Nothing: as the unit file has it. */
static int Limit(lua_State *L, int what)
{
	UgUnit *u = Self(L);
	char why[UG_WHY];
	double v = -1;
	int done;
	if (!lua_isnoneornil(L, 2))
	{
		v = luaL_checknumber(L, 2);
		if (what == UG_LIMIT_ALTITUDE) luaL_argcheck(L, v >= 0 && v <= 10000, 2, "a height in map pixels is expected, 0 to 10,000");
		else luaL_argcheck(L, v >= 0 && v <= 1, 2, "a part of the unit file's value is expected, 0 to 1");
	}
	if (!u->mine) return No(L, NOT_MINE);
	why[0] = 0;
	GAME(done = G->limit(u->unit, what, v, why));
	return Done(L, done, why, "the game did not set it");
}
static int U_SetSpeedLimit(lua_State *L) { return Limit(L, UG_LIMIT_SPEED); }
static int U_SetTurnLimit(lua_State *L) { return Limit(L, UG_LIMIT_TURN); }
static int U_SetAltitude(lua_State *L) { return Limit(L, UG_LIMIT_ALTITUDE); }

/* self:SetHealthBar(shown) --> true, or false and why. Whether the game draws the unit's health
   bar. Drawing only, so it is done on every machine, whichever decides for the unit. */
static int U_SetHealthBar(lua_State *L)
{
	UgUnit *u = Self(L);
	char why[UG_WHY];
	int shown, done;
	luaL_checktype(L, 2, LUA_TBOOLEAN);
	shown = lua_toboolean(L, 2);
	why[0] = 0;
	GAME(done = G->healthBar(u->id, shown, why));
	return Done(L, done, why, "the game did not set it");
}

/* self:GoTo(x, z), self:Halt(), self:Land(), self:TakeOff() --> true, or false and why */
static int Moves(lua_State *L, int what)
{
	UgUnit *u = Self(L);
	char why[UG_WHY];
	double xz[2] = { 0, 0 };
	int done;
	if (what == UG_MOVE_GOTO)
	{
		xz[0] = luaL_checknumber(L, 2);
		xz[1] = luaL_checknumber(L, 3);
		luaL_argcheck(L, xz[0] >= 0 && xz[0] <= 1e6 && xz[1] >= 0 && xz[1] <= 1e6, 2, "a point of the map is expected, in map pixels");
	}
	if (!u->mine) return No(L, NOT_MINE);
	why[0] = 0;
	GAME(done = G->moves(u->unit, what, what == UG_MOVE_GOTO ? xz : NULL, why));
	return Done(L, done, why, "the game did not do it");
}
static int U_GoTo(lua_State *L) { return Moves(L, UG_MOVE_GOTO); }
static int U_Halt(lua_State *L) { return Moves(L, UG_MOVE_HALT); }
static int U_Land(lua_State *L) { return Moves(L, UG_MOVE_LAND); }
static int U_TakeOff(lua_State *L) { return Moves(L, UG_MOVE_TAKEOFF); }

/* ---------------------------------------------------------------------------------- drones, and tasks */

/* Drones are told what to do in their mothership's script, on their unit values; the same words on
   self are for the unit itself. at: the first argument's place. */
static void PointGiven(lua_State *L, int i, double xz[2])
{
	xz[0] = luaL_checknumber(L, i);
	xz[1] = luaL_checknumber(L, i + 1);
	luaL_argcheck(L, xz[0] >= 0 && xz[0] <= 1e6 && xz[1] >= 0 && xz[1] <= 1e6, i, "a point of the map is expected, in map pixels");
}

/* what: UG_TASK_GOTO, ATTACK (a unit or a point), GUARD or PATROL, its arguments from the second on. */
static void TaskGiven(lua_State *L, int what, UgTask *t, const UgUnit *u)
{
	int i;
	memset(t, 0, sizeof *t);
	t->what = what;
	t->piece = -1;
	if (what == UG_TASK_ATTACK && lua_type(L, 2) == LUA_TNUMBER) t->what = UG_TASK_STRIKE;
	switch (t->what)
	{
	case UG_TASK_GOTO: case UG_TASK_STRIKE:
		PointGiven(L, 2, t->points[0]);
		t->count = 1;
		break;
	case UG_TASK_ATTACK: case UG_TASK_GUARD:
		t->target = UnitGiven(L, 2, u);
		luaL_argcheck(L, t->target, 2, what == UG_TASK_ATTACK ? "a unit, or the x and z of a point, is expected" : "a unit is expected");
		break;
	case UG_TASK_PATROL:
		luaL_checktype(L, 2, LUA_TTABLE);
		t->count = (int)lua_objlen(L, 2);
		luaL_argcheck(L, t->count >= 1 && t->count <= UG_PATROL, 2, "a list of 1 to 16 points is expected: { {x, z}, ... }");
		for (i = 0; i < t->count; i++)
		{
			lua_rawgeti(L, 2, i + 1);
			luaL_argcheck(L, lua_istable(L, -1), 2, "a list of points is expected: { {x, z}, ... }");
			lua_rawgeti(L, -1, 1);
			lua_rawgeti(L, -2, 2);
			luaL_argcheck(L, lua_type(L, -1) == LUA_TNUMBER && lua_type(L, -2) == LUA_TNUMBER, 2, "a point is { x, z }, in map pixels");
			t->points[i][0] = lua_tonumber(L, -2);
			t->points[i][1] = lua_tonumber(L, -1);
			luaL_argcheck(L, t->points[i][0] >= 0 && t->points[i][0] <= 1e6 && t->points[i][1] >= 0 && t->points[i][1] <= 1e6, 2, "a point of the map is expected, in map pixels");
			lua_pop(L, 3);
		}
		break;
	default:
		break;
	}
}

static int Tasked(lua_State *L, UgUnit *u, int drone, const UgTask *t)
{
	char why[UG_WHY];
	int done;
	if (!u->mine) return No(L, NOT_MINE);
	why[0] = 0;
	GAME(done = G->task(u->unit, drone, t, why));
	return Done(L, done, why, "the game did not do it");
}

/* self:Attack(unit), self:Attack(x, z), self:Guard(unit), self:Patrol(points) --> true, or false and why */
static int OwnTask(lua_State *L, int what)
{
	UgUnit *u = Self(L);
	UgTask t;
	TaskGiven(L, what, &t, u);
	return Tasked(L, u, 0, &t);
}
static int U_Attack(lua_State *L) { return OwnTask(L, UG_TASK_ATTACK); }
static int U_Guard(lua_State *L) { return OwnTask(L, UG_TASK_GUARD); }
static int U_Patrol(lua_State *L) { return OwnTask(L, UG_TASK_PATROL); }

/* drone:GoTo(x, z), drone:Attack(unit), drone:Attack(x, z), drone:Guard(unit), drone:Patrol(points),
   drone:Halt(), drone:Dock(hardpoint), drone:Repair(), drone:Reclaim([yes]) --> true, or false and why */
static int UnitCalled(lua_State *L)
{
	if (!IsOther(L, 1)) luaL_error(L, "call it on the unit, as unit:Name(...)");
	if (!s_unit || s_unit->gone) luaL_error(L, "a script commands units in its own unit's calls and threads");
	return ((const Other *)lua_touserdata(L, 1))->id;
}

static int DroneTask(lua_State *L, int what)
{
	const int id = UnitCalled(L);
	UgUnit *u = s_unit;
	UgTask t;
	TaskGiven(L, what, &t, u);
	if (what == UG_TASK_DOCK) t.piece = PieceNamed(L, 2, u);
	if (what == UG_TASK_RECLAIM && !lua_isnoneornil(L, 2) && !lua_toboolean(L, 2)) t.what = UG_TASK_KEEP;
	return Tasked(L, u, id, &t);
}
static int D_GoTo(lua_State *L) { return DroneTask(L, UG_TASK_GOTO); }
static int D_Attack(lua_State *L) { return DroneTask(L, UG_TASK_ATTACK); }
static int D_Guard(lua_State *L) { return DroneTask(L, UG_TASK_GUARD); }
static int D_Patrol(lua_State *L) { return DroneTask(L, UG_TASK_PATROL); }
static int D_Halt(lua_State *L) { return DroneTask(L, UG_TASK_HALT); }
static int D_Dock(lua_State *L) { return DroneTask(L, UG_TASK_DOCK); }
static int D_Repair(lua_State *L) { return DroneTask(L, UG_TASK_REPAIR); }
static int D_Reclaim(lua_State *L) { return DroneTask(L, UG_TASK_RECLAIM); }

/* unit:SetBuildSpeed(part) --> true, or false and why. The part of its host's build speed a unit
   under construction gets, 0 to 1; 0 is a pause. */
static int D_SetBuildSpeed(lua_State *L)
{
	const int id = UnitCalled(L);
	const double v = Number(L, 2);
	UgUnit *u = s_unit;
	char why[UG_WHY];
	int done;
	luaL_argcheck(L, v >= 0 && v <= 1, 2, "a build's speed is a part of the unit's own: 0 to 1");
	if (!u->mine) return No(L, NOT_MINE);
	why[0] = 0;
	GAME(done = G->job(u->unit, id, UG_JOB_PAUSE, v == 0, why));
	if (done && v > 0) GAME(done = G->job(u->unit, id, UG_JOB_SPEED, v, why));
	return Done(L, done, why, "it is not under construction on this unit");
}

/* The unit another one is on, or the one whose drone it is, also while it is away; 0: none. */
static int HostOf(const UgUnit *u, int id)
{
	int host;
	GAME(host = G->carrier(id));
	if (!host && SamePlayer(u, id)) GAME(host = G->motherOf(id));
	return host;
}

/* self:SetMenu(name, value) --> true, or false and why. What the unit's menu in the game's HUD shows
   under the name; nil takes it away. The player's own machine draws it, so it is told no other. */
static int U_SetMenu(lua_State *L)
{
	UgUnit *u = Self(L);
	size_t n, length = 0;
	const char *name = luaL_checklstring(L, 2, &n), *text = NULL;
	const int type = lua_type(L, 3);
	UgMenuValue *v;
	int i;
	luaL_argcheck(L, n >= 1 && n < UG_MENU_TEXT && !memchr(name, 0, n), 2, "a name of 1 to 31 bytes is expected");
	luaL_argcheck(L, type == LUA_TNIL || type == LUA_TNONE || type == LUA_TBOOLEAN || type == LUA_TNUMBER || type == LUA_TSTRING, 3, "true, false, a number, a text or nothing is expected");
	if (type == LUA_TSTRING)
	{
		text = lua_tolstring(L, 3, &length);
		luaL_argcheck(L, length <= UG_MENU_TEXT && !memchr(text, 0, length), 3, "a text of up to 32 bytes is expected");
	}
	for (i = 0; i < u->menuCount && strcmp(u->menu[i].name, name); i++) {}
	if (type == LUA_TNIL || type == LUA_TNONE)
	{
		if (i < u->menuCount) memmove(u->menu + i, u->menu + i + 1, (size_t)(--u->menuCount - i) * sizeof *u->menu);
		lua_pushboolean(L, 1);
		return 1;
	}
	if (i == u->menuCount)
	{
		if (i == UG_MENU) return No(L, "a unit's menu has 64 values");
		if (!u->menu) u->menu = (UgMenuValue *)calloc(UG_MENU, sizeof *u->menu);
		if (!u->menu) return No(L, "no memory for it");
		u->menuCount++;
	}
	v = &u->menu[i];
	memset(v, 0, sizeof *v);
	Copy(v->name, sizeof v->name, name);
	v->is = type == LUA_TBOOLEAN ? (lua_toboolean(L, 3) ? UG_MENU_TRUE : UG_MENU_FALSE) : type == LUA_TNUMBER ? UG_MENU_NUMBER : UG_MENU_WORD;
	if (type == LUA_TNUMBER) v->number = Number(L, 3);
	if (text) Copy(v->text, sizeof v->text, text);
	lua_pushboolean(L, 1);
	return 1;
}

/* ---------------------------------------------------------------------------------- self: threads */

/* self:Start(fn, ...): the thread, or nothing when the unit has UG_THREADS */
static int U_Start(lua_State *L)
{
	UgUnit *u = Self(L);
	const int nargs = lua_gettop(L) - 2;
	Thread *t;
	luaL_checktype(L, 2, LUA_TFUNCTION);
	if (nargs > MAX_ARGUMENTS) return luaL_error(L, "a thread takes %d arguments at most", MAX_ARGUMENTS);
	lua_pushvalue(L, 2);
	lua_pushvalue(L, 1);
	lua_insert(L, 3);                           /* self fn self args.. fn */
	lua_insert(L, 3);                           /* self fn fn self args.. */
	t = NewThread(L, u, nargs + 1);
	if (!t)
	{
		Report(u->kind, "a unit can have 64 threads: Start gave nothing");
		return 0;
	}
	if (s_thread && s_thread->tags != LUA_NOREF)
	{   /* what its starter listens for, it listens for */
		lua_newtable(L);
		lua_rawgeti(L, LUA_REGISTRYINDEX, s_thread->tags);
		lua_pushnil(L);
		while (lua_next(L, -2))
		{
			lua_pushvalue(L, -2);
			lua_insert(L, -2);
			lua_rawset(L, -5);
		}
		lua_pop(L, 1);
		t->tags = luaL_ref(L, LUA_REGISTRYINDEX);
	}
	return 1;
}

static int Listens(lua_State *L, const Thread *t, int tag)
{
	int yes;
	if (t->tags == LUA_NOREF) return 0;
	lua_rawgeti(L, LUA_REGISTRYINDEX, t->tags);
	lua_pushvalue(L, tag);
	lua_rawget(L, -2);
	yes = lua_toboolean(L, -1);
	lua_pop(L, 2);
	return yes;
}

static void Signal(lua_State *L, UgUnit *u, int tag)
{
	int i;
	for (i = 0; i < u->threadTop; i++)
	{
		Thread *t = &u->threads[i];
		if (t->state != T_FREE && t != s_thread && Listens(L, t, tag)) Kill(u, t);
	}
}

static void Listen(lua_State *L, Thread *t, int tag)
{
	if (t->tags == LUA_NOREF)
	{
		lua_newtable(L);
		t->tags = luaL_ref(L, LUA_REGISTRYINDEX);
	}
	lua_rawgeti(L, LUA_REGISTRYINDEX, t->tags);
	lua_pushvalue(L, tag);
	lua_pushboolean(L, 1);
	lua_rawset(L, -3);
	lua_pop(L, 1);
}

static void Tag(lua_State *L)
{
	luaL_checkany(L, 2);
	if (lua_isnil(L, 2) || (lua_type(L, 2) == LUA_TNUMBER && lua_tonumber(L, 2) != lua_tonumber(L, 2)))
		luaL_argerror(L, 2, "a tag is any value but nil");
}

static int U_Signal(lua_State *L) { UgUnit *u = Self(L); Tag(L); Signal(L, u, 2); return 0; }
static int U_Listen(lua_State *L) { Self(L); Tag(L); Listen(L, Here(L, "Listen"), 2); return 0; }
/* self:Unlisten(tag): the tag's signal no longer ends this thread; with no tag, no signal does,
   as after COB's set-signal-mask 0. A nil is refused: it is a variable that was never set. */
static int U_Unlisten(lua_State *L)
{
	Thread *t;
	Self(L);
	t = Here(L, "Unlisten");
	if (lua_gettop(L) < 2)
	{
		Unref(&t->tags);
		return 0;
	}
	Tag(L);
	if (t->tags == LUA_NOREF) return 0;
	lua_rawgeti(L, LUA_REGISTRYINDEX, t->tags);
	lua_pushvalue(L, 2);
	lua_pushnil(L);
	lua_rawset(L, -3);
	lua_pop(L, 1);
	return 0;
}
static int U_Restart(lua_State *L)
{
	UgUnit *u = Self(L);
	Thread *t = Here(L, "Restart");
	Tag(L);
	Signal(L, u, 2);
	Listen(L, t, 2);
	return 0;
}

static Thread *ThreadOf(lua_State *L, UgUnit *u, int i)
{
	lua_State *co = lua_tothread(L, i);
	int k;
	if (!co) luaL_argerror(L, i, "a thread from self:Start is expected");
	for (k = 0; k < u->threadTop; k++)
		if (u->threads[k].state != T_FREE && u->threads[k].co == co) return &u->threads[k];
	return NULL;
}

static int U_Stop(lua_State *L)
{
	UgUnit *u = Self(L);
	Thread *t = ThreadOf(L, u, 2);
	if (t) Kill(u, t);
	return 0;
}

static int U_IsRunning(lua_State *L)
{
	UgUnit *u = Self(L);
	const Thread *t = ThreadOf(L, u, 2);
	lua_pushboolean(L, t && !t->dying);
	return 1;
}

/* self:Call(fn, ...): COB's call-script (0x4B191D). fn(self, ...) is started as self:Start starts
   it, and the caller waits until that thread has ended, by itself or by a signal: it goes on in the
   same turn when its slot comes after the called one's, and in the unit's next turn otherwise. */
static int U_Call(lua_State *L)
{
	UgUnit *u = Self(L);
	Thread *const t = Waiter(L, "Call");
	const Thread *child;
	int yielded;
	if (!U_Start(L)) return 0;                  /* no thread to give: said, and the caller goes on */
	child = ThreadOf(L, u, lua_gettop(L));
	if (!child) return 0;
	yielded = lua_yield(L, 0);                  /* fails where it cannot: the thread is said to wait only once it does */
	t->callee = (int)(child - u->threads);
	t->calleeSerial = child->serial;
	t->state = T_CALL;
	return yielded;
}

/* self:Sleep(seconds): whole ticks, as COB's sleep counts them (ms x 30 / 1000, truncated: 0x4B1363).
   Under one tick it is to the unit's next turn, as COB's is (0x4B0DEF wakes a sleep that has run out
   in any turn): the next tick's, or one the game makes in this tick when it starts a function of
   the unit. Never in the turn it is called in: Slice passes each slot once. */
static int U_Sleep(lua_State *L)
{
	UgUnit *u = Self(L);
	Thread *t;
	const double seconds = Number(L, 2);
	int ticks, yielded;
	if (seconds < 0 || seconds > 86400) return luaL_argerror(L, 2, "0 to 86400 seconds");
	t = Waiter(L, "Sleep");
	ticks = (int)(seconds * TICKS + 1e-6);
	yielded = lua_yield(L, 0);                  /* fails where it cannot: the thread is said to sleep only once it does */
	t->state = ticks > 0 ? T_SLEEP : T_READY;
	t->wake = u->ticks + ticks;
	return yielded;
}
/* ---------------------------------------------------------------------------------- messages and shared values */

/* What a unit tells other units of its player, and what a player's units share, are a few bytes:
   the same for the units of this machine, which get them at once, and for the copies on the other
   machines of a network game, which get them through UgGame's send and UgHostReceive. Only the
   machine that decides for a unit sends for it; what arrives starts script:Message or
   script:SharedChanged as a thread of each unit it is for, as a call of the game's is started.

     a message        M_MESSAGE, the sender's number (2 bytes), to whom, the name, the count, the values
       to whom        TO_UNIT and a number; TO_LIST, a count and the numbers; or TO_FILTER, which of
                      F_NAME, F_CATEGORY, F_NEAR, F_BUILT and F_OWNER it has, and each: a text, a text,
                      2 bytes (from the sender), nothing (the builder is the sender), UG_OWNER_* in a byte
     a unit in another's place   M_BECAME, the new unit's number (2 bytes), the number of the unit it
                      replaced (2 bytes), its health (2 bytes), the count, the values
     a unit begun on a piece   M_BUILDS, the number of the unit that builds it (2 bytes), its own (2 bytes)
     a setting of a unit on a piece   M_HARD, the host's number (2 bytes), that unit's (2 bytes), and
                      targetable and the health bar in a byte each: 0 no, 1 yes, 2 left as it is
     a shared value   M_SHARED, the number of the unit that set it (2 bytes), the name, the value
     a text           its length in a byte, and its bytes
     a value          one byte for what it is, and W_INT 4 bytes, W_NUMBER 8, W_TEXT a text,
                      W_UNIT and W_PIECE 2 bytes */
enum { MSG_VALUES = 8, MSG_TEXT = 32, MSG_NAME = 31, MSG_LIST = 32, SHARED_NAMES = 256, SENDS_A_SECOND = 10, SECOND = 30 };
enum { M_MESSAGE = 1, M_SHARED = 2, M_BECAME = 3, M_HARD = 4, M_BUILDS = 5 };
enum { TO_UNIT, TO_LIST, TO_FILTER };
enum { F_NAME = 1, F_CATEGORY = 2, F_NEAR = 4, F_BUILT = 8, F_OWNER = 16 };
enum { W_NIL, W_FALSE, W_TRUE, W_INT, W_NUMBER, W_TEXT, W_UNIT, W_PIECE };

typedef struct Wire { unsigned char bytes[UG_MESSAGE]; int size, over; } Wire;

static void PutBytes(Wire *w, const void *from, size_t n)
{
	if (w->over || w->size + n > sizeof w->bytes) { w->over = 1; return; }
	memcpy(w->bytes + w->size, from, n);
	w->size += (int)n;
}
static void PutByte(Wire *w, int v) { const unsigned char b = (unsigned char)v; PutBytes(w, &b, 1); }
static void PutWord(Wire *w, int v) { const unsigned short b = (unsigned short)v; PutBytes(w, &b, 2); }
static void PutText(Wire *w, const char *text, size_t n) { PutByte(w, (int)n); PutBytes(w, text, n); }

typedef struct Wired { const unsigned char *at, *end; int bad; } Wired;

static const unsigned char *Take(Wired *r, size_t n)
{
	const unsigned char *at = r->at;
	if (r->bad || (size_t)(r->end - r->at) < n) { r->bad = 1; return NULL; }
	r->at += n;
	return at;
}
static int TakeByte(Wired *r) { const unsigned char *b = Take(r, 1); return b ? *b : 0; }
static int TakeWord(Wired *r) { const unsigned char *b = Take(r, 2); unsigned short v = 0; if (b) memcpy(&v, b, 2); return v; }
static void TakeText(Wired *r, char *to, size_t room)
{
	const size_t n = (size_t)TakeByte(r);
	const unsigned char *b = n < room ? Take(r, n) : NULL;
	to[0] = 0;
	if (!b) { r->bad = 1; return; }
	memcpy(to, b, n);
	to[n] = 0;
}

/* A unit a script names: another unit's value, or the unit's own table. 0: neither. */
static int UnitGiven(lua_State *L, int i, const UgUnit *u)
{
	int same;
	if (i < 0) i = lua_gettop(L) + 1 + i;
	if (IsOther(L, i)) return ((const Other *)lua_touserdata(L, i))->id;
	if (!u || u->self == LUA_NOREF || !lua_istable(L, i)) return 0;
	lua_rawgeti(L, LUA_REGISTRYINDEX, u->self);
	same = lua_rawequal(L, -1, i);
	lua_pop(L, 1);
	return same ? u->id : 0;
}

static int Named(int id) { return id > 0 && id < UG_UNIT_IDS; }

static const char *NameGiven(lua_State *L, int i, size_t *n)
{
	const char *name = luaL_checklstring(L, i, n);
	if (!*n || *n > MSG_NAME || memchr(name, 0, *n)) luaL_argerror(L, i, "a name of 1 to 31 bytes is expected");
	return name;
}

static void PutValue(lua_State *L, Wire *w, int i, const UgUnit *u, int shared)
{
	switch (lua_type(L, i))
	{
	case LUA_TNONE: case LUA_TNIL:
		PutByte(w, W_NIL);
		return;
	case LUA_TBOOLEAN:
		PutByte(w, lua_toboolean(L, i) ? W_TRUE : W_FALSE);
		return;
	case LUA_TNUMBER:
	{
		const double v = Number(L, i);
		if (v >= -2147483647.0 && v <= 2147483647.0 && (double)(int)v == v)
		{
			const int whole = (int)v;
			PutByte(w, W_INT);
			PutBytes(w, &whole, 4);
		}
		else
		{
			PutByte(w, W_NUMBER);
			PutBytes(w, &v, 8);
		}
		return;
	}
	case LUA_TSTRING:
	{
		size_t n;
		const char *text = lua_tolstring(L, i, &n);
		if (n > MSG_TEXT) luaL_argerror(L, i, "a text of at most 32 bytes is expected");
		PutByte(w, W_TEXT);
		PutText(w, text, n);
		return;
	}
	default:
		if (!shared && IsPiece(L, i))
		{
			PutByte(w, W_PIECE);
			PutWord(w, ((const Piece *)lua_touserdata(L, i))->index);
			return;
		}
		if (!shared && Named(UnitGiven(L, i, u)))
		{
			PutByte(w, W_UNIT);
			PutWord(w, UnitGiven(L, i, u));
			return;
		}
	}
	luaL_argerror(L, i, shared ? "a number, a text, true, false or nothing is expected"
	                           : "a number, a text, true, false, a unit or a piece is expected");
}

/* One value off the wire, for the unit `to`: a piece is that unit's of the same number. 0, and
   nothing pushed, for bytes that are no value. With L NULL the value is only passed over. */
static int TakeValue(lua_State *L, Wired *r, const UgUnit *to)
{
	const int what = TakeByte(r);
	const unsigned char *b;
	switch (what)
	{
	case W_NIL: if (L) lua_pushnil(L); break;
	case W_FALSE: case W_TRUE: if (L) lua_pushboolean(L, what == W_TRUE); break;
	case W_INT:
	{
		int v = 0;
		if ((b = Take(r, 4)) != NULL) memcpy(&v, b, 4);
		if (L) lua_pushinteger(L, v);
		break;
	}
	case W_NUMBER:
	{
		double v = 0;
		if ((b = Take(r, 8)) != NULL) memcpy(&v, b, 8);
		if (v != v || v - v != 0) r->bad = 1;
		if (L) lua_pushnumber(L, v);
		break;
	}
	case W_TEXT:
	{
		const size_t n = (size_t)TakeByte(r);
		b = n <= MSG_TEXT ? Take(r, n) : NULL;
		if (!b) r->bad = 1;
		if (L) lua_pushlstring(L, b ? (const char *)b : "", b ? n : 0);
		break;
	}
	case W_UNIT:
	{
		const int id = TakeWord(r);
		if (!L) break;
		if (Named(id)) PushUnit(L, to, id);
		else lua_pushnil(L);
		break;
	}
	case W_PIECE:
	{
		const int index = TakeWord(r);
		if (!L) break;
		if (to) PushPieceAt(L, to->kind, index);
		else lua_pushnil(L);
		break;
	}
	default:
		r->bad = 1;
		if (L) lua_pushnil(L);
	}
	return !r->bad;
}

/* The value on top, a text: one of 1 to 31 bytes, for the filter's `key`. */
static void FilterText(lua_State *L, const char *key, char to[32])
{
	size_t n = 0;
	const char *text = lua_type(L, -1) == LUA_TSTRING ? lua_tolstring(L, -1, &n) : NULL;
	if (!text || !n || n > MSG_NAME || memchr(text, 0, n)) luaL_error(L, "a filter's %s is a text of 1 to 31 bytes", key);
	memcpy(to, text, n + 1);
}

/* The value on top: "me", "ally" or "enemy", or a list of them. */
static int OwnersGiven(lua_State *L)
{
	static const char WHO[] = "a filter's owner is \"me\", \"ally\" or \"enemy\", or a list of them";
	const int list = lua_istable(L, -1), count = list ? (int)lua_objlen(L, -1) : 1;
	int i, owners = 0;
	for (i = 1; i <= count; i++)
	{
		const char *who;
		if (list) lua_rawgeti(L, -1, i);
		else lua_pushvalue(L, -1);
		who = lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : "";
		if (!strcmp(who, "me")) owners |= UG_OWNER_ME;
		else if (!strcmp(who, "ally")) owners |= UG_OWNER_ALLY;
		else if (!strcmp(who, "enemy")) owners |= UG_OWNER_ENEMY;
		else luaL_error(L, WHO);
		lua_pop(L, 1);
	}
	if (!owners) luaL_error(L, WHO);
	return owners;
}

/* One field of a filter that the game answers by itself, its value on top: 1, and it is in f; 0 for
   any other field. */
static int FilterField(lua_State *L, const char *key, UgFilter *f, const UgUnit *u)
{
	if (!strcmp(key, "category")) FilterText(L, key, f->category);
	else if (!strcmp(key, "owner")) f->owners = OwnersGiven(L);
	else if (!strcmp(key, "near"))
	{
		f->near_ = UnitGiven(L, -1, u);
		if (!f->near_) luaL_error(L, "a filter's near is a unit, such as near = self, and within how far from it");
	}
	else if (!strcmp(key, "within"))
	{
		const double v = lua_type(L, -1) == LUA_TNUMBER ? lua_tonumber(L, -1) : -1;
		if (!(v >= 0 && v <= 65535)) luaL_error(L, "a filter's within is a distance from 0 to 65535 map pixels");
		f->within = (int)v;
	}
	else if (!strcmp(key, "builder"))
	{
		f->builtBy = UnitGiven(L, -1, u);
		if (!f->builtBy) luaL_error(L, "a filter's builder is a unit, such as builder = self");
	}
	else return 0;
	return 1;
}

/* The filter of a message, which every machine answers by itself: what is not of the game's own
   fields is a mistake. */
static void FilterGiven(lua_State *L, int i, UgFilter *f, const UgUnit *u)
{
	memset(f, 0, sizeof *f);
	f->within = -1;
	luaL_checktype(L, i, LUA_TTABLE);
	lua_pushnil(L);
	while (lua_next(L, i))
	{
		const char *key = lua_type(L, -2) == LUA_TSTRING ? lua_tostring(L, -2) : "a key that is no text";
		if (!strcmp(key, "name")) FilterText(L, key, f->name);
		else if (!FilterField(L, key, f, u))
			luaL_error(L, "a message goes by name, category, owner, near, within and builder, not by %s: send it to a list from Game.Units", key);
		lua_pop(L, 1);
	}
	if (f->within >= 0 && !f->near_) luaL_error(L, "a filter's within goes with near: near = self");
	if ((f->near_ && f->near_ != u->id) || (f->builtBy && f->builtBy != u->id)) luaL_error(L, "a message's near and builder are the unit that sends it: self");
}

static int IsList(lua_State *L, int i) { return HasMeta(L, i, s_listMeta) || lua_objlen(L, i) > 0; }

/* To whom: a unit, a list of units, or a filter. 0: a list with no one in it. */
static int PutTarget(lua_State *L, Wire *w, int i, const UgUnit *u)
{
	const int one = UnitGiven(L, i, u);
	if (one)
	{
		if (!Named(one)) luaL_argerror(L, i, "there is no such unit");
		PutByte(w, TO_UNIT);
		PutWord(w, one);
		return 1;
	}
	luaL_argcheck(L, lua_istable(L, i), i, "a unit, a list of units or a filter is expected");
	if (IsList(L, i))
	{
		const int count = (int)lua_objlen(L, i);
		int k;
		if (count > MSG_LIST) luaL_argerror(L, i, "a list of at most 32 units is expected; a filter reaches more");
		PutByte(w, TO_LIST);
		PutByte(w, count);
		for (k = 1; k <= count; k++)
		{
			int id;
			lua_rawgeti(L, i, k);
			id = UnitGiven(L, lua_gettop(L), u);
			lua_pop(L, 1);
			if (!Named(id)) luaL_argerror(L, i, "a list of units is expected");
			PutWord(w, id);
		}
		return count > 0;
	}
	else
	{
		UgFilter f;
		FilterGiven(L, i, &f, u);
		PutByte(w, TO_FILTER);
		PutByte(w, (f.name[0] ? F_NAME : 0) | (f.category[0] ? F_CATEGORY : 0) | (f.within >= 0 ? F_NEAR : 0) | (f.builtBy ? F_BUILT : 0) | (f.owners ? F_OWNER : 0));
		if (f.name[0]) PutText(w, f.name, strlen(f.name));
		if (f.category[0]) PutText(w, f.category, strlen(f.category));
		if (f.within >= 0) PutWord(w, f.within);
		if (f.owners) PutByte(w, f.owners);
		return 1;
	}
}

static int PushCallback(lua_State *L, const Kind *k, const char *name);

/* The first unit of kind number i when its script can be told so: the units of the others are not looked at. */
static UgUnit *Hearers(lua_State *L, int i, const char *callback)
{
	const Kind *k = s_kinds[i];
	if (!k || k->state != K_RUNS || !PushCallback(L, k, callback)) return NULL;
	lua_pop(L, 1);
	return k->units;
}

/* script[callback](self, name, ...) as a thread of `to`, the count values after the name on L's
   top, which it takes. It first runs at the unit's next tick: on the sender's machine and on every
   other a unit hears a message a tick after it came, never inside the call that sent it. */
static void Told(lua_State *L, UgUnit *to, const char *callback, int count)
{
	Thread *t;
	if (to->gone || to->kind->state != K_RUNS || !PushCallback(L, to->kind, callback))
	{
		lua_pop(L, count);
		return;
	}
	lua_insert(L, -(count + 1));                /* fn values.. */
	lua_rawgeti(L, LUA_REGISTRYINDEX, to->self);
	lua_insert(L, -(count + 1));                /* fn self values.. */
	t = NewThread(L, to, count + 1);
	if (!t)
	{
		Report(to->kind, "a unit can have 64 threads: what it was told is lost");
		return;
	}
	lua_pop(L, 1);
	t->state = T_SLEEP;
	t->wake = to->ticks + 1;
}

static UgUnit *ById(int id) { return Named(id) ? s_byId[id] : NULL; }

/* The values as a COB script takes them: up to four whole numbers. A unit is its number, true and
   false are 1 and 0, and what is no number is 0. */
static int CobValues(const unsigned char *values, const unsigned char *end, int count, int out[4])
{
	Wired r;
	int i;
	r.at = values; r.end = end; r.bad = 0;
	for (i = 0; i < count && i < 4; i++)
	{
		const int what = r.at < r.end ? *r.at : W_NIL;
		const unsigned char *const at = r.at + 1;
		out[i] = 0;
		if (!TakeValue(NULL, &r, NULL)) return i;
		if (what == W_TRUE) out[i] = 1;
		else if (what == W_INT) memcpy(&out[i], at, 4);
		else if (what == W_NUMBER) { double v; memcpy(&v, at, 8); out[i] = Near(v); }
		else if (what == W_UNIT) { unsigned short id; memcpy(&id, at, 2); out[i] = id; }
	}
	return i;
}

/* The message's sender, its name and its values, read again from `values` for each unit: a piece
   is the receiver's own. */
static void Hand(lua_State *L, UgUnit *to, const char *name, int from, const unsigned char *values, const unsigned char *end, int count)
{
	Wired r;
	int i;
	r.at = values; r.end = end; r.bad = 0;
	luaL_checkstack(L, count + 8, "a message");
	PushUnit(L, to, from);
	lua_pushstring(L, name);
	for (i = 0; i < count; i++) TakeValue(L, &r, to);
	Told(L, to, "Message", count + 2);
}

/* What the script set for the unit numbered `id`; made if there is none and `make` is set, NULL without room. */
static Said *SaidOf(UgUnit *u, int id, int make)
{
	int i;
	for (i = 0; i < u->saidCount; i++) if (u->said[i].id == id) return &u->said[i];
	if (!make || u->saidCount == UG_HARDPOINTS) return NULL;
	u->said[u->saidCount].id = id;
	u->said[u->saidCount].since = u->ticks;
	u->said[u->saidCount].targetable = u->said[u->saidCount].bar = -1;
	return &u->said[u->saidCount++];
}

static void SharedArrive(lua_State *L, Wired *r, int from)
{
	char name[MSG_NAME + 1];
	const unsigned char *value;
	Wired again;
	int player, had, has, k;
	UgUnit *u;
	TakeText(r, name, sizeof name);
	value = r->at;
	if (!TakeValue(NULL, r, NULL) || r->at != r->end || !name[0] || *value == W_UNIT || *value == W_PIECE) return;
	GAME(player = G->playerOf(from));
	if (player < 0 || player >= LC_MAX_PLAYERS) return;
	lua_rawgeti(L, LUA_REGISTRYINDEX, s_shared);
	lua_rawgeti(L, -1, player + 1);
	if (!lua_istable(L, -1))
	{
		lua_pop(L, 1);
		lua_newtable(L);
		lua_pushvalue(L, -1);
		lua_rawseti(L, -3, player + 1);
	}
	lua_getfield(L, -1, name);                  /* shared its old */
	again.at = value; again.end = r->end; again.bad = 0;
	TakeValue(L, &again, NULL);                 /* shared its old new */
	had = !lua_isnil(L, -2);
	has = !lua_isnil(L, -1);
	if (lua_rawequal(L, -1, -2) || (has && !had && s_sharedCount[player] >= SHARED_NAMES))
	{
		lua_pop(L, 4);
		return;
	}
	s_sharedCount[player] += has - had;
	lua_pushvalue(L, -1);
	lua_setfield(L, -4, name);
	lua_replace(L, -4);                         /* new its old */
	lua_pop(L, 2);                              /* new */
	for (k = 0; k < s_kindCount; k++)
		for (u = Hearers(L, k, "SharedChanged"); u; u = u->next)
		{
			int theirs;
			GAME(theirs = G->playerOf(u->id));
			if (theirs != player) continue;
			luaL_checkstack(L, 8, "a shared value");
			lua_pushstring(L, name);
			lua_pushvalue(L, -2);
			Told(L, u, "SharedChanged", 2);
		}
	lua_pop(L, 1);
}

/* What a unit sent, here or on another machine. In a protected call. Bytes that are not whole, a
   sender that is gone and a unit of another player do nothing. */
static void Arrive(lua_State *L, const unsigned char *bytes, int size)
{
	Wired r;
	UgFilter f;
	char name[MSG_NAME + 1];
	int ids[MSG_LIST], to, n = 0, count, i, what, from, player, k;
	const unsigned char *values;
	UgUnit *u;
	r.at = bytes; r.end = bytes + size; r.bad = 0;
	what = TakeByte(&r);
	from = TakeWord(&r);
	if (r.bad || !Named(from)) return;
	if (what == M_SHARED) { SharedArrive(L, &r, from); return; }
	if (what == M_BECAME)
	{   /* from: the new unit; then the one it replaced, which may be gone by now */
		const int old = TakeWord(&r), health = TakeWord(&r);
		count = TakeByte(&r);
		values = r.at;
		if (r.bad || count > MSG_VALUES) return;
		for (i = 0; i < count; i++) if (!TakeValue(NULL, &r, NULL)) return;
		if (r.at != r.end) return;
		GAME(G->became(from, old, health));     /* also for a unit with no Lua script */
		if ((u = ById(from)) == NULL) return;
		r.at = values;
		luaL_checkstack(L, count + 8, "a unit in another's place");
		PushUnit(L, u, old);
		for (i = 0; i < count; i++) TakeValue(L, &r, u);
		Told(L, u, "Became", count + 1);
		return;
	}
	if (what == M_BUILDS)
	{
		const int begun = TakeWord(&r);
		if (!r.bad && r.at == r.end && Named(begun)) GAME(G->begun(from, begun));
		return;
	}
	if (what == M_HARD)
	{
		const int on = TakeWord(&r), targetable = TakeByte(&r), bar = TakeByte(&r);
		Said *s;
		char why[UG_WHY];
		int same;
		u = ById(from);
		if (r.bad || r.at != r.end || !u || !Named(on)) return;
		same = SamePlayer(u, on);
		s = same ? SaidOf(u, on, 1) : NULL;
		if (!s) return;
		if (targetable < 2) s->targetable = (signed char)targetable;
		if (bar < 2)
		{
			s->bar = (signed char)bar;
			GAME(G->healthBar(on, bar, why));
		}
		return;
	}
	if (what != M_MESSAGE) return;
	memset(&f, 0, sizeof f);
	f.within = -1;
	to = TakeByte(&r);
	if (to == TO_UNIT) ids[n++] = TakeWord(&r);
	else if (to == TO_LIST)
	{
		n = TakeByte(&r);
		if (n > MSG_LIST) return;
		for (i = 0; i < n; i++) ids[i] = TakeWord(&r);
	}
	else if (to == TO_FILTER)
	{
		const int has = TakeByte(&r);
		if (has & ~(F_NAME | F_CATEGORY | F_NEAR | F_BUILT | F_OWNER)) return;
		if (has & F_NAME) TakeText(&r, f.name, sizeof f.name);
		if (has & F_CATEGORY) TakeText(&r, f.category, sizeof f.category);
		if (has & F_NEAR) { f.within = TakeWord(&r); f.near_ = from; }
		if (has & F_BUILT) f.builtBy = from;    /* the units the sender built: a filter names no other builder */
		if (has & F_OWNER) f.owners = TakeByte(&r) & (UG_OWNER_ME | UG_OWNER_ALLY | UG_OWNER_ENEMY);
	}
	else return;
	TakeText(&r, name, sizeof name);
	count = TakeByte(&r);
	values = r.at;
	if (r.bad || !name[0] || count > MSG_VALUES) return;
	for (i = 0; i < count; i++) if (!TakeValue(NULL, &r, NULL)) return;
	if (r.at != r.end) return;
	GAME(player = G->playerOf(from));
	if (player < 0) return;
	{
		int cob[4];
		const int cobCount = CobValues(values, r.end, count, cob);
		if (to == TO_FILTER)
		{
			for (k = 0; k < s_kindCount; k++)
				for (u = Hearers(L, k, "Message"); u; u = u->next)
				{
					int passes;
					GAME(passes = G->passes(from, u->id, &f));
					if (passes) Hand(L, u, name, from, values, r.end, count);
				}
			GAME(G->tell(from, 0, &f, name, cob, cobCount));
			return;
		}
		for (i = 0; i < n; i++)
		{
			int theirs;
			GAME(theirs = G->playerOf(ids[i]));
			if (theirs != player) continue;
			u = ById(ids[i]);
			if (u) Hand(L, u, name, from, values, r.end, count);
			else GAME(G->tell(from, ids[i], NULL, name, cob, cobCount));
		}
	}
}

/* Ten a second for a unit, counted in its own ticks. */
static int MaySend(UgUnit *u)
{
	if (u->ticks - u->sendFrom >= SECOND || u->ticks < u->sendFrom)
	{
		u->sendFrom = u->ticks;
		u->sends = 0;
	}
	if (u->sends >= SENDS_A_SECOND) return 0;
	u->sends++;
	return 1;
}

static int Sent(lua_State *L, UgUnit *u, Wire *w)
{
	if (w->over) return No(L, "it is too long to send: a message is 200 bytes with its name, its values and whom it is for");
	if (!MaySend(u)) return No(L, "a unit sends ten times a second");
	Arrive(L, w->bytes, w->size);
	GAME(G->send(u->unit, w->bytes, w->size));
	lua_pushboolean(L, 1);
	return 1;
}

/* A message with the target already written: the name at index i and the values after it. */
static int Message(lua_State *L, UgUnit *u, Wire *w, int i)
{
	const int top = lua_gettop(L);
	size_t n;
	const char *name = NameGiven(L, i, &n);
	int k;
	if (top - i > MSG_VALUES) luaL_error(L, "a message carries up to 8 values");
	PutText(w, name, n);
	PutByte(w, top - i);
	for (k = i + 1; k <= top; k++) PutValue(L, w, k, u, 0);
	return Sent(L, u, w);
}

/* self:Send(to, name, ...) --> true, or false and why. to: a unit of the unit's player, a list of
   them, or a filter { owner =, name =, category =, near = self, within =, builder = self }; {} is all
   of the player's own. */
static int U_Send(lua_State *L)
{
	UgUnit *u = Self(L);
	Wire w;
	size_t n;
	NameGiven(L, 3, &n);
	if (!u->mine) return No(L, NOT_MINE);
	memset(&w, 0, sizeof w);
	PutByte(&w, M_MESSAGE);
	PutWord(&w, u->id);
	if (!PutTarget(L, &w, 2, u))
	{   /* an empty list: said, and no one hears it */
		lua_pushboolean(L, 1);
		return 1;
	}
	return Message(L, u, &w, 3);
}

/* self:Become(form) --> self, or false and why: the unit goes on as that form of script.forms from
   the end of this tick, the same unit with the same script. The other machines see it change by
   what the engine sends of every unit.
   self:Become(name, ...) --> the unit that took this one's place, or false and why. The values
   go to the new unit's script:Became(old, ...), on every machine, as a message's do. */
static int ChangeForm(lua_State *L, UgUnit *u, const Form *f)
{
	char why[UG_WHY];
	int done;
	if (lua_gettop(L) > 2) luaL_error(L, "Become carries no values to a form: it is the same unit, and self is kept");
	if (!u->mine) return No(L, NOT_MINE);
	if (!f->runs) return No(L, lua_pushfstring(L, "%s cannot be a form of this unit: the errors say why", f->unit));
	why[0] = 0;
	GAME(done = G->change(u->unit, f->unit, f->seconds, why));
	why[sizeof why - 1] = 0;
	if (!done) return No(L, why[0] ? why : "the game does not change it");
	lua_pushvalue(L, 1);
	return 1;
}

static int U_Become(lua_State *L)
{
	UgUnit *u = Self(L);
	const int top = lua_gettop(L);
	size_t n;
	const char *name = luaL_checklstring(L, 2, &n);
	char why[UG_WHY];
	Wire w;
	LcUnit o;
	int id, k;
	unsigned short made;
	luaL_argcheck(L, n >= 1 && n <= MSG_NAME && !memchr(name, 0, n), 2, "a unit's name is expected");
	for (k = 0; k < u->kind->formCount; k++)
		if (!strcmp(u->kind->forms[k].name, name)) return ChangeForm(L, u, &u->kind->forms[k]);
	if (top - 2 > MSG_VALUES) luaL_error(L, "Become carries up to 8 values");
	memset(&w, 0, sizeof w);
	PutByte(&w, M_BECAME);
	PutWord(&w, 0);                             /* the new unit's number, once there is one */
	PutWord(&w, u->id);
	PutWord(&w, 0);                             /* and its health */
	PutByte(&w, top - 2);
	for (k = 3; k <= top; k++) PutValue(L, &w, k, u, 0);
	if (!u->mine) return No(L, NOT_MINE);
	if (w.over) return No(L, "the values are too long to send: 200 bytes in all");
	why[0] = 0;
	GAME(id = G->become(u->unit, name, why));
	why[sizeof why - 1] = 0;
	if (id <= 0) return No(L, why[0] ? why : "the game did not make it");
	made = (unsigned short)id;
	memcpy(w.bytes + 1, &made, 2);
	memset(&o, 0, sizeof o);
	GAME(G->other(u->unit, id, &o));
	made = (unsigned short)o.health;
	memcpy(w.bytes + 5, &made, 2);
	Arrive(L, w.bytes, w.size);
	GAME(G->send(u->unit, w.bytes, w.size));
	PushUnit(L, u, id);
	return 1;
}

/* self:SetShared(name, value) --> true, or false and why. value: a number, a text, true, false,
   or nothing, which takes the name away. */
static int U_SetShared(lua_State *L)
{
	UgUnit *u = Self(L);
	Wire w;
	size_t n;
	const char *name = NameGiven(L, 2, &n);
	int player, has;
	lua_settop(L, 3);
	memset(&w, 0, sizeof w);
	PutByte(&w, M_SHARED);
	PutWord(&w, u->id);
	PutText(&w, name, n);
	PutValue(L, &w, 3, u, 1);
	if (!u->mine) return No(L, NOT_MINE);
	GAME(player = G->playerOf(u->id));
	if (player < 0 || player >= LC_MAX_PLAYERS) return No(L, "the unit has no player");
	lua_rawgeti(L, LUA_REGISTRYINDEX, s_shared);
	lua_rawgeti(L, -1, player + 1);
	has = 0;
	if (lua_istable(L, -1))
	{
		lua_getfield(L, -1, name);
		has = !lua_isnil(L, -1);
		lua_pop(L, 1);
	}
	lua_pop(L, 2);
	if (!has && !lua_isnil(L, 3) && s_sharedCount[player] >= SHARED_NAMES) return No(L, "a player has 256 shared values");
	return Sent(L, u, &w);
}

/* ---------------------------------------------------------------------------------- weapons */

static void PushWeapon(lua_State *L, const UgUnit *u, int w);

/* The slot of the weapon table at i, when it is u's own: self.weapons[n]. 0 for any other table. */
static int WeaponSlot(lua_State *L, int i, const UgUnit *u)
{
	int slot, same;
	lua_pushliteral(L, "index");
	lua_rawget(L, i);
	slot = lua_type(L, -1) == LUA_TNUMBER ? (int)lua_tointeger(L, -1) : 0;
	lua_pop(L, 1);
	if (slot < 1 || slot > UG_WEAPONS) return 0;
	lua_rawgeti(L, LUA_REGISTRYINDEX, u->self);
	lua_pushliteral(L, "weapons");
	lua_rawget(L, -2);
	if (lua_istable(L, -1)) lua_rawgeti(L, -1, slot);
	else lua_pushnil(L);
	same = lua_rawequal(L, -1, i);
	lua_pop(L, 3);
	return same ? slot : 0;
}

/* The table on top is a weapon of u's: its functions and its fields, and whose it is. */
static void MarkWeapon(lua_State *L, const UgUnit *u)
{
	lua_rawgeti(L, LUA_REGISTRYINDEX, s_weaponMeta);
	lua_setmetatable(L, -2);
	lua_rawgeti(L, LUA_REGISTRYINDEX, s_weaponOf);
	lua_pushvalue(L, -2);
	lua_pushinteger(L, u->id);
	lua_rawset(L, -3);
	lua_pop(L, 1);
}

/* A weapon's facts by its name, one table a weapon for every script; 0 and nothing for a name the game has not. */
static int PushWeaponInfo(lua_State *L, const char *name)
{
	LcWeaponInfo w;
	int known;
	if (!G->facts.weaponInfo) return 0;
	lua_rawgeti(L, LUA_REGISTRYINDEX, s_weaponInfos);
	lua_getfield(L, -1, name);                  /* under the game's own spelling, which weapon.info asks by: no search for those */
	if (lua_istable(L, -1)) { lua_remove(L, -2); return 1; }
	lua_pop(L, 1);
	memset(&w, 0, sizeof w);
	GAME(known = G->facts.weaponInfo(name, &w));
	if (!known) { lua_pop(L, 1); return 0; }
	lua_getfield(L, -1, w.name);
	if (!lua_istable(L, -1))
	{
		lua_pop(L, 1);
		LcPushWeaponInfo(L, &w);
		lua_pushvalue(L, -1);
		lua_setfield(L, -3, w.name);
	}
	lua_remove(L, -2);
	return 1;
}

/* The unit whose weapon the table at i is, and its slot: the running unit, or a finished unit of its
   player that it carries or whose mothership it is. NULL for any other table. */
static UgUnit *WeaponOwner(lua_State *L, int i, int *slot)
{
	UgUnit *u = s_unit, *e;
	int id, built;
	*slot = 0;
	if (!u || u->gone || !lua_istable(L, i)) return NULL;
	lua_rawgeti(L, LUA_REGISTRYINDEX, s_weaponOf);
	lua_pushvalue(L, i);
	lua_rawget(L, -2);
	id = (int)lua_tointeger(L, -1);
	lua_pop(L, 2);
	e = ById(id);
	if (!e || e->gone || e->self == LUA_NOREF || (*slot = WeaponSlot(L, i, e)) == 0) return NULL;
	if (e == u) return e;
	GAME(built = G->built(id));
	return built && SamePlayer(u, id) && HostOf(u, id) == u->id ? e : NULL;
}

/* What the game tells of a weapon: weapon.name, weapon.info, weapon.target and weapon.reloadLeft. */
static const char *const WEAPON_FIELDS[] = { "name", "info", "target", "reloadLeft", NULL };
static int WeaponField(const char *key)
{
	int i;
	for (i = 0; key && WEAPON_FIELDS[i]; i++) if (!strcmp(WEAPON_FIELDS[i], key)) return i;
	return -1;
}

static int WeaponIndex(lua_State *L)
{
	char name[32];
	const UgUnit *owner;
	int slot, has, f, stock = -1, other = 0;
	double xyz[3] = { 0, 0, 0 };
	lua_pushvalue(L, 2);
	lua_rawget(L, lua_upvalueindex(1));
	if (!lua_isnil(L, -1)) return 1;
	lua_pop(L, 1);
	f = WeaponField(lua_type(L, 2) == LUA_TSTRING ? lua_tostring(L, 2) : NULL);
	if (f < 0 || !s_unit || s_unit->gone || (owner = WeaponOwner(L, 1, &slot)) == NULL) return 0;
	switch (f)
	{
	case 2:                                     /* the unit it aims at, or the point */
		GAME(has = G->weaponTarget(owner->unit, slot, &other, xyz));
		if (has == 1) { PushUnit(L, s_unit, other); return 1; }
		if (has != 2) return 0;
		lua_createtable(L, 0, 3);
		lua_pushnumber(L, xyz[0]); lua_setfield(L, -2, "x");
		lua_pushnumber(L, xyz[1]); lua_setfield(L, -2, "y");
		lua_pushnumber(L, xyz[2]); lua_setfield(L, -2, "z");
		return 1;
	case 3:                                     /* seconds until it may fire: 0 now, and without end with nothing in its stockpile */
		GAME(has = G->weaponReload(owner->unit, slot, &stock));
		if (has < 0) return 0;
		lua_pushnumber(L, stock == 0 ? HUGE_VAL : has / 30.0);
		return 1;
	}
	name[0] = 0;
	GAME(has = G->weaponName(owner->unit, slot, name));
	name[sizeof name - 1] = 0;
	if (!has) return 0;
	if (f == 0) { lua_pushstring(L, name); return 1; }
	return PushWeaponInfo(L, name);
}

static int WeaponNew(lua_State *L)
{
	const char *key = lua_type(L, 2) == LUA_TSTRING ? lua_tostring(L, 2) : NULL;
	if (WeaponField(key) >= 0)
		return luaL_error(L, "weapon.%s is the game's: a script reads it%s", key, *key == 't' ? ", and weapon:SetTarget changes it" : ", and keeps its own values under other names");
	lua_settop(L, 3);
	lua_rawset(L, 1);
	return 0;
}

static UgUnit *Weapon(lua_State *L, int *slot)
{
	UgUnit *u = s_unit;
	if (!u || u->gone) luaL_error(L, "a script acts on its own unit, in that unit's calls and threads");
	u = WeaponOwner(L, 1, slot);
	if (!u) luaL_error(L, "call it on a weapon of the unit, as self.weapons[1]:Name(...)");
	return u;
}

/* What a weapon is to hit: a unit's number, or 0 and the point's x and z in xz. */
static int Aimed(lua_State *L, double xz[2])
{
	if (lua_type(L, 2) != LUA_TNUMBER || lua_isnone(L, 3)) return OtherOf(L, 2, s_unit);
	xz[0] = lua_tonumber(L, 2);
	xz[1] = luaL_checknumber(L, 3);
	luaL_argcheck(L, xz[0] >= 0 && xz[0] <= 1e6 && xz[1] >= 0 && xz[1] <= 1e6, 2, "a point of the map is expected, in map pixels");
	return 0;
}

/* weapon:CanHit(unit), weapon:CanHit(x, z) --> whether the weapon may shoot at it and reaches it from here */
static int W_CanHit(lua_State *L)
{
	int slot, can;
	double xz[2];
	UgUnit *u = Weapon(L, &slot);
	const int other = Aimed(L, xz);
	GAME(can = G->weaponCanHit(u->unit, slot, other, other ? NULL : xz));
	lua_pushboolean(L, can);
	return 1;
}

/* weapon:SetTarget(unit), weapon:SetTarget(x, z) --> true, or false and why. The game aims the weapon at it while it can. */
static int W_SetTarget(lua_State *L)
{
	int slot, taken;
	double xz[2];
	UgUnit *u = Weapon(L, &slot);
	const int other = Aimed(L, xz);
	if (!u->mine) return No(L, NOT_MINE);
	GAME(taken = G->weaponPrefer(u->unit, slot, other, other ? NULL : xz));
	if (!taken) return No(L, other ? "the weapon cannot hit that unit now" : "the weapon cannot hit that point now");
	lua_pushboolean(L, 1);
	return 1;
}

/* weapon:ClearTarget() --> true, or false and why. The weapon has no target, and the game picks its next. */
static int W_ClearTarget(lua_State *L)
{
	int slot;
	UgUnit *u = Weapon(L, &slot);
	if (!u->mine) return No(L, NOT_MINE);
	GAME(G->weaponClear(u->unit, slot));
	lua_pushboolean(L, 1);
	return 1;
}

static const luaL_Reg WEAPON[] = { { "CanHit", W_CanHit }, { "SetTarget", W_SetTarget }, { "ClearTarget", W_ClearTarget }, { NULL, NULL } };

/* Game.WeaponInfo(name) --> what the weapon's file says of it, or nothing */
static int T_WeaponInfo(lua_State *L)
{
	return PushWeaponInfo(L, luaL_checkstring(L, 1));
}

/* ---------------------------------------------------------------------------------- self: building on its pieces */

/* Which of the kind's hardpoints the piece is; -1: none. */
static int HardAt(const Kind *k, int piece)
{
	int h;
	for (h = 0; h < k->hardCount; h++)
		if (k->hard[h].piece == piece) return h;
	return -1;
}

/* What the unit built and carries on the hardpoint: its number, finished or not; 0: nothing. */
static int OnHardpoint(const UgUnit *u, int h) { return G->onPiece(u->unit, u->kind->hard[h].piece, 1); }

/* The hardpoint the value at i names, by the name the script gave it or by its piece; -1: none. */
static int HardGiven(lua_State *L, int i, const Kind *k)
{
	int h;
	if (lua_type(L, i) != LUA_TSTRING) return HardAt(k, OwnPiece(L, i, k));    /* no hardpoint has the piece -1 */
	for (h = k->hardCount - 1; h >= 0 && _stricmp(k->hard[h].name, lua_tostring(L, i)); h--) {}
	return h;
}

/* self:UnitOn(piece) --> the unit on the piece or hardpoint, also while it is under construction, or nothing */
static int U_UnitOn(lua_State *L)
{
	UgUnit *u = Self(L);
	const int piece = PieceNamed(L, 2, u);
	int id;
	GAME(id = G->onPiece(u->unit, piece, 0));
	if (!id) return 0;
	PushUnit(L, u, id);
	return 1;
}

/* The first free hardpoint a unit of the type can be built on; -1: none now, -2: none takes it. */
static int FreePlace(const UgUnit *u, const char *name)
{
	int h, is, none = -2;
	for (h = 0; h < u->kind->hardCount; h++)
	{
		const Hardpoint *s = &u->kind->hard[h];
		if (!BuiltOn(s) || !Takes(s, name)) continue;
		none = -1;
		GAME(is = PieceIsFree(u, s->piece));
		if (is) return s->piece;
	}
	return none;
}

/* self:Build(name [, hardpoint]) --> the unit, whose progress is under 1 until it is finished, or
   false and why. With no hardpoint, on the first free one that takes it. */
static int U_Build(lua_State *L)
{
	UgUnit *u = Self(L);
	size_t n;
	const char *name = luaL_checklstring(L, 2, &n);
	char why[UG_WHY];
	int id, h, piece;
	luaL_argcheck(L, n >= 1 && n <= MSG_NAME && !memchr(name, 0, n), 2, "a unit's name is expected");
	if (lua_isnoneornil(L, 3))
	{
		if (!u->mine) return No(L, NOT_MINE);
		piece = FreePlace(u, name);
		if (piece < 0) return No(L, lua_pushfstring(L, piece == -1 ? "no hardpoint that takes a %s is free" : "no hardpoint of the unit takes a %s", name));
	}
	else
	{
		piece = PieceNamed(L, 3, u);
		h = HardAt(u->kind, piece);
		if (h < 0 || !BuiltOn(&u->kind->hard[h])) luaL_argerror(L, 3, "script.hardpoints names nothing there that units are built on: holds = \"build\", \"extension\" or \"drone\"");
		if (!u->mine) return No(L, NOT_MINE);
		if (!Takes(&u->kind->hard[h], name)) return No(L, lua_pushfstring(L, "the hardpoint %s takes no %s", u->kind->hard[h].name, name));
	}
	why[0] = 0;
	GAME(id = G->build(u->unit, name, piece, why));
	why[sizeof why - 1] = 0;
	if (id <= 0) return No(L, why[0] ? why : "the game did not start it");
	PushUnit(L, u, id);
	return 1;
}

/* self:Remove(unit) --> true, or false and why. A unit this one built and carries leaves the game,
   under construction or finished. */
static int U_Remove(lua_State *L)
{
	UgUnit *u = Self(L);
	const int other = OtherOf(L, 2, u);
	char why[UG_WHY];
	int done;
	if (!u->mine) return No(L, NOT_MINE);
	why[0] = 0;
	GAME(done = G->removeBuilt(u->unit, other, why));
	return Done(L, done, why, "the game did not take it off");
}

/* What the health bar of the unit `id` on the hardpoint is to be: the script's word for that unit,
   or the hardpoint's; -1: neither says. */
static int BarOf(UgUnit *u, int h, int id)
{
	const Said *s = SaidOf(u, id, 0);
	return s && s->bar >= 0 ? s->bar : u->kind->hard[h].bar;
}

/* unit:SetTargetable(yes), unit:SetHealthBar(yes) --> true, or false and why: of a unit on this one's
   pieces, or a drone of its. Sent, since the machine of whoever shoots decides what a shot hurts. */
static int SaySetting(lua_State *L, int targetable)
{
	const int id = UnitCalled(L);
	UgUnit *u = s_unit;
	int yes;
	Wire w;
	luaL_checktype(L, 2, LUA_TBOOLEAN);
	yes = lua_toboolean(L, 2);
	if (!u->mine) return No(L, NOT_MINE);
	if (!SamePlayer(u, id) || HostOf(u, id) != u->id) return No(L, "it is not on this unit, nor a drone of its");
	if (targetable)
	{
		int piece = -1, flies = 0, on, h;
		GAME(on = G->aboard(u->id, id, &piece, &flies));
		h = on ? HardAt(u->kind, piece) : -1;
		if (h < 0 || !HOLDS[u->kind->hard[h].holds].mayTargetable) return No(L, "only an extension, or a drone in its dock, is hit by itself or not");
	}
	memset(&w, 0, sizeof w);
	PutByte(&w, M_HARD);
	PutWord(&w, u->id);
	PutWord(&w, id);
	PutByte(&w, targetable ? yes : 2);
	PutByte(&w, targetable ? 2 : yes);
	return Sent(L, u, &w);
}
static int D_SetTargetable(lua_State *L) { return SaySetting(L, 1); }
static int D_SetHealthBar(lua_State *L) { return SaySetting(L, 0); }

/* A place: the unit at i, or the x and z at i and i + 1. 0: the unit is gone or out of sight. */
static int PlaceAt(lua_State *L, int i, UgUnit *u, double xyz[3])
{
	const int id = UnitGiven(L, i, u);
	int seen;
	if (id)
	{
		GAME(seen = G->place(u->unit, id == u->id ? 0 : id, xyz, NULL, NULL));
		return seen;
	}
	if (lua_type(L, i) != LUA_TNUMBER) luaL_argerror(L, i, "a unit, or the x and z of a point, is expected");
	xyz[0] = Number(L, i);
	xyz[1] = 0;
	xyz[2] = Number(L, i + 1);
	return 1;
}

/* unit:DistanceTo(unit), unit:DistanceTo(x, z) --> map pixels over the ground; unit:AngleTo(...) -->
   degrees, as unit.heading counts them (COB's ATAN). Nothing for a unit that is gone or out of sight. */
static int Between(lua_State *L, int angle)
{
	UgUnit *u = s_unit;
	double from[3], to[3], dx, dz, most;
	int v;
	if (!u || u->gone || !UnitGiven(L, 1, u)) return luaL_error(L, "call it on a unit, as unit:%s(...), in a unit's calls and threads", angle ? "AngleTo" : "DistanceTo");
	if (!PlaceAt(L, 2, u, to) || !PlaceAt(L, 1, u, from)) return 0;
	dx = to[0] - from[0];
	dz = to[2] - from[2];
	if (!angle) { lua_pushnumber(L, sqrt(dx * dx + dz * dz)); return 1; }
	most = fabs(dx) > fabs(dz) ? fabs(dx) : fabs(dz);
	if (most > 0) { dx *= 1e6 / most; dz *= 1e6 / most; }     /* the engine takes whole numbers */
	GAME(v = G->get(u->unit, 14, (int)dx, (int)dz, 0, 0));
	lua_pushnumber(L, Degrees(v));
	return 1;
}
static int A_DistanceTo(lua_State *L) { return Between(L, 0); }
static int A_AngleTo(lua_State *L) { return Between(L, 1); }

/* The functions of a unit that is not the script's own. */
static const luaL_Reg UNIT[] = {
	{ "GoTo", D_GoTo }, { "Attack", D_Attack }, { "Guard", D_Guard }, { "Patrol", D_Patrol }, { "Halt", D_Halt }, { "Dock", D_Dock },
	{ "Repair", D_Repair }, { "Reclaim", D_Reclaim }, { "SetBuildSpeed", D_SetBuildSpeed }, { "SetTargetable", D_SetTargetable },
	{ "SetHealthBar", D_SetHealthBar }, { "DistanceTo", A_DistanceTo }, { "AngleTo", A_AngleTo }, { NULL, NULL } };

static const luaL_Reg METHODS[] = {
	{ "Turn", U_Turn }, { "Move", U_Move }, { "Spin", U_Spin }, { "StopSpin", U_StopSpin },
	{ "Show", U_Show }, { "Hide", U_Hide }, { "Cache", U_Cache }, { "DontCache", U_DontCache },
	{ "Shade", U_Shade }, { "DontShade", U_DontShade },
	{ "WaitTurn", U_WaitTurn }, { "WaitMove", U_WaitMove }, { "IsTurning", U_IsTurning }, { "IsMoving", U_IsMoving },
	{ "PiecePosition", U_PiecePosition }, { "PieceAngle", U_PieceAngle }, { "PieceOffset", U_PieceOffset }, { "Explode", U_Explode }, { "Emit", U_Emit },
	{ "Get", U_Get }, { "Set", U_Set }, { "SetOn", U_SetOn }, { "SetArmored", U_SetArmored }, { "SetBusy", U_SetBusy },
	{ "SetBuildStance", U_SetBuildStance }, { "SetYardOpen", U_SetYardOpen }, { "SetBuggerOff", U_SetBuggerOff },
	{ "Attach", U_Attach }, { "Detach", U_Detach }, { "Build", U_Build }, { "Remove", U_Remove }, { "UnitOn", U_UnitOn },
	{ "SetSpeedLimit", U_SetSpeedLimit }, { "SetTurnLimit", U_SetTurnLimit }, { "SetAltitude", U_SetAltitude }, { "SetHealthBar", U_SetHealthBar },
	{ "GoTo", U_GoTo }, { "Halt", U_Halt }, { "Land", U_Land }, { "TakeOff", U_TakeOff },
	{ "Attack", U_Attack }, { "Guard", U_Guard }, { "Patrol", U_Patrol }, { "DistanceTo", A_DistanceTo }, { "AngleTo", A_AngleTo },
	{ "Start", U_Start }, { "Signal", U_Signal }, { "Listen", U_Listen }, { "Unlisten", U_Unlisten }, { "Restart", U_Restart },
	{ "Stop", U_Stop }, { "IsRunning", U_IsRunning }, { "Call", U_Call }, { "Sleep", U_Sleep },
	{ "Send", U_Send }, { "SetShared", U_SetShared }, { "SetMenu", U_SetMenu }, { "Become", U_Become },
	{ NULL, NULL } };

/* ---------------------------------------------------------------------------------- players, and what a unit is */

/* A player as a script holds it: its facts are read when they are asked for. Two of one player are equal. */
static void PushPlayer(lua_State *L, int id)
{
	Player *p = (Player *)lua_newuserdata(L, sizeof *p);
	p->id = id;
	lua_rawgeti(L, LUA_REGISTRYINDEX, s_playerMeta);
	lua_setmetatable(L, -2);
}

static void PushProxy(lua_State *L, int meta, int id)
{
	Proxy *p = (Proxy *)lua_newuserdata(L, sizeof *p);
	p->id = id;
	lua_rawgeti(L, LUA_REGISTRYINDEX, meta);
	lua_setmetatable(L, -2);
}

static int PlayerIndex(lua_State *L)
{
	const int id = ((const Player *)lua_touserdata(L, 1))->id;
	const char *key = lua_type(L, 2) == LUA_TSTRING ? lua_tostring(L, 2) : "";
	LcPlayer p;
	int has;
	if (!strcmp(key, "id")) { lua_pushinteger(L, id); return 1; }
	if (!s_unit || s_unit->gone) return 0;
	if (!strcmp(key, "shared"))
	{   /* what a player's own units share, and no other's */
		GAME(has = G->playerOf(s_unit->id));
		if (has + 1 != id) return 0;
		PushProxy(L, s_sharedMeta, id);
		return 1;
	}
	memset(&p, 0, sizeof p);
	GAME(has = G->player(s_unit->unit, id, &p));
	return has ? LcPlayerField(L, &p, key) : 0;
}

static int PlayerEqual(lua_State *L)
{
	lua_pushboolean(L, HasMeta(L, 1, s_playerMeta) && HasMeta(L, 2, s_playerMeta) && ((const Player *)lua_touserdata(L, 1))->id == ((const Player *)lua_touserdata(L, 2))->id);
	return 1;
}

static int PlayerText(lua_State *L)
{
	lua_pushfstring(L, "player %d", ((const Player *)lua_touserdata(L, 1))->id);
	return 1;
}

/* player.shared.NAME: the value the player's units have under the name */
static int SharedIndex(lua_State *L)
{
	const int id = ((const Proxy *)lua_touserdata(L, 1))->id;
	int player = -1;
	if (lua_type(L, 2) != LUA_TSTRING || !s_unit || s_unit->gone) return 0;
	GAME(player = G->playerOf(s_unit->id));
	if (player + 1 != id) return 0;
	lua_rawgeti(L, LUA_REGISTRYINDEX, s_shared);
	lua_rawgeti(L, -1, id);
	if (!lua_istable(L, -1)) return 0;
	lua_pushvalue(L, 2);
	lua_rawget(L, -2);
	return 1;
}

/* unit.menu.NAME: what the unit's script set with self:SetMenu */
static int MenuIndex(lua_State *L)
{
	const UgUnit *e = ById(((const Proxy *)lua_touserdata(L, 1))->id);
	const char *key = lua_type(L, 2) == LUA_TSTRING ? lua_tostring(L, 2) : NULL;
	int i;
	if (!key || !e || e->gone || !s_unit || !SamePlayer(s_unit, e->id)) return 0;
	for (i = 0; i < e->menuCount && strcmp(e->menu[i].name, key); i++) {}
	if (i == e->menuCount) return 0;
	switch (e->menu[i].is)
	{
	case UG_MENU_NUMBER: lua_pushnumber(L, e->menu[i].number); break;
	case UG_MENU_WORD: lua_pushstring(L, e->menu[i].text); break;
	default: lua_pushboolean(L, e->menu[i].is == UG_MENU_TRUE); break;
	}
	return 1;
}

/* Upvalue 1: how the values are changed, or that they are not. */
static int ReadOnly(lua_State *L) { return luaL_error(L, "%s", lua_tostring(L, lua_upvalueindex(1))); }

/* The facts of a unit type, one table a type for every script; 0 and nothing for a name the game has not. */
static int PushInfoOf(lua_State *L, const char *name)
{
	LcUnitInfo t;
	int known;
	if (!G->facts.unitInfo || !*name) return 0;
	lua_rawgeti(L, LUA_REGISTRYINDEX, s_unitInfos);
	lua_getfield(L, -1, name);
	if (!lua_istable(L, -1))
	{
		lua_pop(L, 1);
		memset(&t, 0, sizeof t);
		GAME(known = G->facts.unitInfo(name, &t));
		if (!known) { lua_pop(L, 1); return 0; }
		LcPushUnitInfo(L, &G->facts, &t);
		lua_pushvalue(L, -1);
		lua_setfield(L, -3, name);
	}
	lua_remove(L, -2);
	return 1;
}

/* What the unit `id` is on its host: the word of the hardpoint it was built on; else what it is
   carried as. The hardpoint's name with it, or "" for a unit away or out of sight. NULL: it has no host. */
static const char *RoleOf(const UgUnit *u, int id, char hardpoint[32])
{
	int host, mother = 0, piece = -1, flies = 0, on, h = -1, made = 0;
	const UgUnit *e;
	hardpoint[0] = 0;
	GAME(host = G->carrier(id));
	if (SamePlayer(u, id)) GAME(mother = G->motherOf(id));
	if (!host) return mother ? HOLDS[UG_HOLDS_DRONE].name : NULL;
	GAME(on = G->aboard(host, id, &piece, &flies));
	e = ById(host);
	if (on && e && !e->gone && piece >= 0 && piece < e->kind->pieceCount)
	{
		h = HardAt(e->kind, piece);
		Copy(hardpoint, 32, h >= 0 ? e->kind->hard[h].name : e->kind->pieceNames[piece]);
		made = h >= 0 && BuiltOn(&e->kind->hard[h]) && BuiltHere(e, id);
	}
	if (mother == host) return HOLDS[UG_HOLDS_DRONE].name;
	return made ? HOLDS[e->kind->hard[h].holds].name : HOLDS[flies ? UG_HOLDS_AIRCRAFT : UG_HOLDS_PASSENGER].name;
}

/* The longest reload of the unit's weapons, in seconds: what the engine starts COB's SetMaxReloadTime with. */
static double LongestReload(const UgUnit *e)
{
	double most = 0;
	int slot, has;
	for (slot = 1; slot <= UG_WEAPONS && G->facts.weaponInfo; slot++)
	{
		char name[32] = "";
		LcWeaponInfo w;
		GAME(has = G->weaponName(e->unit, slot, name));
		if (!has) continue;
		name[sizeof name - 1] = 0;
		memset(&w, 0, sizeof w);
		GAME(has = G->facts.weaponInfo(name, &w));
		if (has && w.reload > most) most = w.reload;
	}
	return most;
}

/* unit.queue: { { name = , count = }, ... }: what the player has queued, in order */
static void PushQueue(lua_State *L, const UgUnit *e)
{
	UgQueued q[UG_JOBS];
	int count = 0, i;
	GAME(count = G->queued(e->unit, q, UG_JOBS));
	if (count > UG_JOBS) count = UG_JOBS;
	lua_createtable(L, count, 0);
	for (i = 0; i < count; i++)
	{
		q[i].name[sizeof q[i].name - 1] = 0;
		lua_createtable(L, 0, 2);
		lua_pushstring(L, q[i].name);
		lua_setfield(L, -2, "name");
		lua_pushinteger(L, q[i].count);
		lua_setfield(L, -2, "count");
		lua_rawseti(L, -2, i + 1);
	}
}

/* The field f of the unit `id`, as the script of u is told it: 1 and the value; 0 and nothing for
   what u's player does not see, or what only the player's own units have. */
static int PushField(lua_State *L, UgUnit *u, int id, int f)
{
	static const char *const LAYERS[] = { "ground", "air", "carried" };
	static const char *const MOVES[] = { "hold", "maneuver", "roam" }, *const FIRES[] = { "hold", "return", "atwill" };
	const int own = id == u->id, asked = own ? 0 : id;
	char text[32];
	UgUnit *e = ById(id);
	int v = 0, has;
	if (e && e->gone) e = NULL;
	switch (f)
	{
	case FD_ID:
		lua_pushinteger(L, id);
		return 1;
	case FD_MINE:
		if (!own) break;
		lua_pushboolean(L, u->mine);
		return 1;
	case FD_X: case FD_Y: case FD_Z: case FD_VX: case FD_VY: case FD_VZ: case FD_HEADING:
	{
		double xyz[3] = { 0, 0, 0 }, heading = 0, velocity[3] = { 0, 0, 0 };
		GAME(has = G->place(u->unit, asked, xyz, &heading, velocity));
		if (!has) return 0;
		lua_pushnumber(L, f == FD_HEADING ? heading : f >= FD_VX ? velocity[f - FD_VX] : xyz[f - FD_X]);
		return 1;
	}
	case FD_LAYER:
	{
		double xyz[3];
		GAME(has = G->place(u->unit, asked, xyz, NULL, NULL));
		if (!has) return 0;
		if (own) GAME(v = G->layer(u->unit));
		else GAME(v = G->layerOf(id));
		lua_pushstring(L, LAYERS[v == UG_LAYER_AIR ? 1 : v == UG_LAYER_CARRIED ? 2 : 0]);
		return 1;
	}
	case FD_ORDER:
	{
		UgOrder o;
		if (!SamePlayer(u, id)) return 0;
		memset(&o, 0, sizeof o);
		if (own) GAME(has = G->order(u->unit, &o));
		else GAME(has = G->orderOf(id, &o));
		if (!has) return 0;
		o.kind[sizeof o.kind - 1] = 0;
		PushOrder(L, u, &o);
		return 1;
	}
	case FD_HOST:
		v = HostOf(u, id);
		if (!v) return 0;
		PushUnit(L, u, v);
		return 1;
	case FD_ROLE: case FD_HARDPOINT:
	{
		const char *role = RoleOf(u, id, text);
		if (f == FD_HARDPOINT) role = text[0] ? text : NULL;
		if (!role) return 0;
		lua_pushstring(L, role);
		return 1;
	}
	case FD_WEAPONS:                            /* of a unit this one hosts, that unit's own weapon tables */
		if (own || !e || e->self == LUA_NOREF || !SamePlayer(u, id) || HostOf(u, id) != u->id) return 0;
		GAME(has = G->built(id));
		if (!has) return 0;
		lua_rawgeti(L, LUA_REGISTRYINDEX, e->self);
		lua_pushliteral(L, "weapons");
		lua_rawget(L, -2);
		return lua_istable(L, -1) ? 1 : 0;
	case FD_ON: case FD_ARMORED: case FD_BUSY: case FD_BUILDSTANCE: case FD_YARDOPEN: case FD_BUGGEROFF: case FD_FIRESTATE: case FD_MOVESTATE:
	{
		static const int GETS[] = { 1, 20, 6, 5, 18, 19, 3, 2 };   /* COB's numbers for them, FD_ON on */
		const int get = GETS[f - FD_ON];
		if (!SamePlayer(u, id)) return 0;
		has = 1;
		if (own) GAME(v = G->get(u->unit, get, 0, 0, 0, 0));
		else GAME(has = G->getOf(id, get, &v));
		if (!has) return 0;
		if (f != FD_FIRESTATE && f != FD_MOVESTATE) { lua_pushboolean(L, v != 0); return 1; }
		if (v < 0 || v > 2) return 0;
		lua_pushstring(L, f == FD_FIRESTATE ? FIRES[v] : MOVES[v]);
		return 1;
	}
	case FD_QUEUE: case FD_MENU: case FD_LONGESTRELOAD:
		if (!e || !SamePlayer(u, id)) return 0;
		if (f == FD_QUEUE) PushQueue(L, e);
		else if (f == FD_MENU) PushProxy(L, s_menuMeta, id);
		else lua_pushnumber(L, LongestReload(e));
		return 1;
	default:
		break;
	}
	{
		LcUnit o;
		memset(&o, 0, sizeof o);
		GAME(has = G->other(u->unit, asked, &o));
		if (f == FD_INFO)
		{   /* a script can count on its own */
			if (PushInfoOf(L, has && o.name[0] ? o.name : own ? u->kind->name : "")) return 1;
			if (own) lua_newtable(L);
			return own;
		}
		if (!has) return 0;
		if (f == FD_OWNER)
		{
			if (!o.player) return 0;
			PushPlayer(L, o.player);
			return 1;
		}
		if ((f == FD_BUILDING || f == FD_BUILDPROGRESS) && !o.building[0] && e && SamePlayer(u, id))
		{   /* what a Lua unit builds on its pieces is under no order of its */
			UgJob now;
			GAME(v = G->jobs(e->unit, &now, 1));
			if (v > 0)
			{
				TypeName(u, now.id, o.building);
				o.buildProgress = now.left < 0 ? 1 : now.left > 1 ? 0 : 1 - now.left;
				o.seesEconomy = 1;
			}
		}
		return LcUnitField(L, &o, FIELDS[f].name);
	}
}

/* The field the key at 2 names, by the table under upvalue `at`; -1: none. */
static int FieldAt(lua_State *L, int at)
{
	int f;
	if (lua_type(L, 2) != LUA_TSTRING) return -1;
	lua_pushvalue(L, 2);
	lua_rawget(L, lua_upvalueindex(at));
	f = (int)lua_tointeger(L, -1) - 1;
	lua_pop(L, 1);
	return f;
}

/* What a unit's own table lacks: the script has it (upvalue 1), or the functions of every unit (2),
   or it is a field, which the game tells (3). */
static int SelfIndex(lua_State *L)
{
	int i, f;
	UgUnit *u;
	for (i = 1; i <= 2; i++)
	{
		lua_pushvalue(L, 2);
		lua_rawget(L, lua_upvalueindex(i));
		if (!lua_isnil(L, -1)) return 1;
		lua_pop(L, 1);
	}
	f = FieldAt(L, 3);
	if (f < 0 || f == FD_WEAPONS) return 0;
	u = Self(L);
	return PushField(L, u, u->id, f);
}

static int FieldError(lua_State *L, int f)
{
	if (FIELDS[f].set) return luaL_error(L, "unit.%s is the game's: a script reads it, and self:%s changes it", FIELDS[f].name, FIELDS[f].set);
	return luaL_error(L, "unit.%s is the game's: a script reads it, and keeps its own values under other names", FIELDS[f].name);
}

static int SelfNew(lua_State *L)
{
	const int f = FieldAt(L, 1);
	if (f >= 0 && f != FD_WEAPONS) return FieldError(L, f);
	lua_settop(L, 3);
	lua_rawset(L, 1);
	return 0;
}

static int SelfText(lua_State *L)
{
	UgUnit *u;
	lua_rawgeti(L, LUA_REGISTRYINDEX, s_selves);
	lua_pushvalue(L, 1);
	lua_rawget(L, -2);
	u = (UgUnit *)lua_touserdata(L, -1);
	if (u) lua_pushfstring(L, "unit %d", u->id);
	else lua_pushliteral(L, "a unit that is gone");
	return 1;
}

/* ---------------------------------------------------------------------------------- Game */

static Kind *KindHere(lua_State *L)
{
	Kind *k = s_loading ? s_loading : s_unit ? s_unit->kind : NULL;
	if (!k) luaL_error(L, "there is no unit script here");
	return k;
}

/* Game.UnitScript{ ... }: the file's one description of its unit kind, and the table of its callbacks */
static int T_UnitScript(lua_State *L)
{
	if (!s_loading) return luaL_error(L, "Game.UnitScript is called while the file loads");
	if (s_loadScript != LUA_NOREF) return luaL_error(L, "Game.UnitScript is called once in a file");
	luaL_checktype(L, 1, LUA_TTABLE);
	lua_pushvalue(L, 1);
	s_loadScript = luaL_ref(L, LUA_REGISTRYINDEX);
	lua_settop(L, 1);
	return 1;
}

static void PushPiece(lua_State *L, Kind *k, const char *name)
{
	char low[64];
	size_t i;
	for (i = 0; i < sizeof low - 1 && name[i]; i++) low[i] = (name[i] >= 'A' && name[i] <= 'Z') ? name[i] + 32 : name[i];
	low[i] = 0;
	lua_rawgeti(L, LUA_REGISTRYINDEX, k->pieces);
	lua_getfield(L, -1, low);
	lua_remove(L, -2);
	if (lua_isnil(L, -1)) luaL_error(L, "%s has no piece \"%s\"", k->name, name);
}

/* Game.Pieces("a", "b", ...) --> a, b, ... */
static int T_Pieces(lua_State *L)
{
	Kind *k = KindHere(L);
	const int n = lua_gettop(L);
	int i;
	luaL_checkstack(L, n, "too many pieces");
	for (i = 1; i <= n; i++) PushPiece(L, k, luaL_checkstring(L, i));
	return n;
}

/* Game.PieceList("turret%d", 8) --> { turret1 .. turret8 } */
static int T_PieceList(lua_State *L)
{
	Kind *k = KindHere(L);
	const char *pattern = luaL_checkstring(L, 1), *at = strstr(pattern, "%d");
	const int n = (int)luaL_checkinteger(L, 2);
	char name[64];
	int i;
	if (!at || strlen(pattern) > 40 || strchr(at + 2, '%') || memchr(pattern, '%', at - pattern)) return luaL_argerror(L, 1, "a name with one %d is expected");
	if (n < 0 || n > 1024) return luaL_argerror(L, 2, "0 to 1024");
	lua_createtable(L, n, 0);
	for (i = 1; i <= n; i++)
	{
		_snprintf(name, sizeof name - 1, "%.*s%d%s", (int)(at - pattern), pattern, i, at + 2);
		name[sizeof name - 1] = 0;
		PushPiece(L, k, name);
		lua_rawseti(L, -2, i);
	}
	return 1;
}

/* Game.Include("scripts/common/x.lua"): runs it with this file's globals, and gives what it returns */
static int T_Include(lua_State *L)
{
	const char *path = luaL_checkstring(L, 1), *c;
	size_t size = 0;
	void *data;
	int bad, own, folders = 0;
	if (!s_loading) return luaL_error(L, "Game.Include is called while the file loads");
	if (_strnicmp(path, "scripts/", 8) || strchr(path, '\\') || strstr(path, "//") || !LcInsideGame(path))
		return luaL_argerror(L, 1, "only files under scripts/ can be read");
	/* What the game's unit check counts of the shared files, and no other: with a file it does not
	   count, two players' units could run different scripts in one game. */
	for (c = path + 8; *c; c++) folders += *c == '/';
	if (_stricmp(c - 4, ".lua")) return luaL_argerror(L, 1, "only .lua files can be read");
	if (folders > UG_FOLDERS) return luaL_error(L, "%s lies more than %d folders deep under scripts/", path, UG_FOLDERS);
	GAME(own = G->unitsOwn(path));
	if (own) return luaL_error(L, "%s is a unit's own script: what units share goes in a file of another name", path);
	if (s_including == MAX_INCLUDES) return luaL_error(L, "files include one another %d deep: one includes itself", MAX_INCLUDES);
	GAME(data = G->read(path, &size));
	if (!data) return luaL_error(L, "there is no %s", path);
	bad = LcLoadText(L, data, size, path);
	GAME(G->release(data));
	if (bad) return lua_error(L);
	lua_rawgeti(L, LUA_REGISTRYINDEX, s_loadEnv);
	lua_setfenv(L, -2);
	s_including++;
	lua_call(L, 0, 1);
	s_including--;
	return 1;
}

/* The unit whose script asks the game. */
static UgUnit *Asking(lua_State *L, const char *what)
{
	if (!s_unit || s_unit->gone) luaL_error(L, "%s is called in a callback or a thread, not while the file loads", what);
	return s_unit;
}

/* Game.Random(low, high): a whole number from low to high, from the game's own draw */
static int T_Random(lua_State *L)
{
	const double low = floor(Number(L, 1)), high = floor(Number(L, 2));
	if (!s_unit) return luaL_error(L, "Game.Random is the game's own draw: it is called in a callback or a thread, not while the file loads");
	if (low < -1e9 || high > 1e9 || high < low) return luaL_error(L, "Game.Random(low, high) takes whole numbers, low first");
	{
		int drawn;
		GAME(drawn = G->random((int)(high - low) + 1));
		lua_pushnumber(L, low + drawn);
	}
	return 1;
}

/* A point of the map in COB's packing, whole map pixels: x in the high word and z added to it. */
static int Packed(lua_State *L, int ix, int iz)
{
	const double x = floor(Number(L, ix)), z = floor(Number(L, iz));
	if (x < 0 || x > 32767 || z < 0 || z > 32767) luaL_error(L, "a point of the map is expected: x and z from 0 to 32767, in map pixels");
	return ((int)x << 16) + (int)z;
}

/* Game.GroundHeight(x, z) --> the ground's height there, in map pixels: COB's GROUND_HEIGHT */
static int T_GroundHeight(lua_State *L)
{
	const int xz = Packed(L, 1, 2);
	int v;
	const UgUnit *u = Asking(L, "Game.GroundHeight");
	GAME(v = G->get(u->unit, 16, xz, 0, 0, 0));
	lua_pushnumber(L, v / 65536.0);
	return 1;
}

/* Game.Unit(id) --> the unit of that number, if the owner of the unit whose script this is sees it */
static int T_Unit(lua_State *L)
{
	const int id = Int(L, 1);
	UgUnit *u = Asking(L, "Game.Unit");
	LcUnit o;
	int seen;
	memset(&o, 0, sizeof o);
	GAME(seen = G->other(u->unit, id == u->id ? 0 : id, &o));
	if (id <= 0 || !seen) return 0;
	PushUnit(L, u, id);
	return 1;
}

/* Game.Player(id) --> the player of that number, or nothing; Game.Players() --> all of them */
static int T_Player(lua_State *L)
{
	const int id = Int(L, 1);
	UgUnit *u = Asking(L, "Game.Player");
	LcPlayer p;
	int has = 0;
	if (id >= 1 && id <= LC_MAX_PLAYERS) GAME(has = G->player(u->unit, id, &p));
	if (!has) return 0;
	PushPlayer(L, id);
	return 1;
}

static int T_Players(lua_State *L)
{
	UgUnit *u = Asking(L, "Game.Players");
	LcPlayer p;
	int id, has, n = 0;
	lua_newtable(L);
	for (id = 1; id <= LC_MAX_PLAYERS; id++)
	{
		GAME(has = G->player(u->unit, id, &p));
		if (!has) continue;
		PushPlayer(L, id);
		lua_rawseti(L, -2, ++n);
	}
	return 1;
}

/* Whether the value at i, a text or a list of texts, has this one, capitals or not. */
static int AmongTexts(lua_State *L, int i, const char *text)
{
	const int list = lua_istable(L, i), count = list ? (int)lua_objlen(L, i) : 1;
	int n, is = 0;
	for (n = 1; n <= count && !is; n++)
	{
		if (list) lua_rawgeti(L, i, n);
		else lua_pushvalue(L, i);
		is = lua_type(L, -1) == LUA_TSTRING && !_stricmp(lua_tostring(L, -1), text);
		lua_pop(L, 1);
	}
	return is;
}

/* The value on top is a text or a list of texts, each good; else it is a mistake. */
static void TextsGiven(lua_State *L, const char *key, int (*good)(const char *text))
{
	const int list = lua_istable(L, -1), count = list ? (int)lua_objlen(L, -1) : 1;
	int n;
	for (n = 1; n <= count; n++)
	{
		int is;
		if (list) lua_rawgeti(L, -1, n);
		else lua_pushvalue(L, -1);
		is = lua_type(L, -1) == LUA_TSTRING && good(lua_tostring(L, -1));
		lua_pop(L, 1);
		if (!is) luaL_error(L, "a filter's %s is one of its words, or a list of them", key);
	}
	if (count < 1) luaL_error(L, "a filter's %s is one of its words, or a list of them", key);
}
static int IsRole(const char *text)
{
	int i;
	for (i = 1; i < HOLDS_COUNT; i++) if (!strcmp(HOLDS[i].name, text)) return 1;
	return 0;
}
static int IsCategory(const char *text) { return *text && strlen(text) <= MSG_NAME; }

/* Whether the unit's type fits the filter at stack place `filter`, each type asked once: what was
   found is in the table at `known`. */
static int TypeFits(lua_State *L, const UgUnit *u, int id, int filter, int known)
{
	char name[32];
	int fits;
	TypeName(u, id, name);
	if (!name[0]) return 0;                     /* a unit that hides what it is */
	lua_getfield(L, known, name);
	if (lua_isnil(L, -1))
	{
		LcUnitInfo t;
		int has;
		memset(&t, 0, sizeof t);
		GAME(has = G->facts.unitInfo(name, &t));
		fits = has && LcInfoFits(L, &G->facts, filter, &t);
		lua_pushboolean(L, fits);
		lua_setfield(L, known, name);
	}
	else fits = lua_toboolean(L, -1);
	lua_pop(L, 1);
	return fits;
}

/* Game.Units([filter]) --> the units that fit it, the player's own unless `owner` says otherwise. The
   filter's fields are owner, near and within, host, role, builder, category, and any of a unit's info. */
static int T_Units(lua_State *L)
{
	enum { FILTER = 1, INFO = 2, KNOWN = 3, ROLE = 4, CATEGORY = 5 };
	UgUnit *u = Asking(L, "Game.Units");
	UgFilter f;
	int few[512], *ids = few, room = sizeof few / sizeof few[0], count, host = 0, info = 0, i, n = 0;
	lua_settop(L, 1);
	lua_newtable(L);
	lua_newtable(L);
	lua_pushnil(L);
	lua_pushnil(L);
	memset(&f, 0, sizeof f);
	f.within = -1;
	if (!lua_isnil(L, FILTER))
	{
		luaL_checktype(L, FILTER, LUA_TTABLE);
		lua_pushnil(L);
		while (lua_next(L, FILTER))
		{
			const char *key = lua_type(L, -2) == LUA_TSTRING ? lua_tostring(L, -2) : "";
			if (!*key) return luaL_error(L, "a filter is a table such as { owner = \"enemy\", flies = true }");
			if (!strcmp(key, "selected")) return luaL_error(L, "filter: what the player has selected is known to widgets alone");
			if (!strcmp(key, "host"))
			{
				host = UnitGiven(L, -1, u);
				if (!host) return luaL_error(L, "a filter's host is a unit, such as host = self");
			}
			else if (!strcmp(key, "role"))
			{
				TextsGiven(L, key, IsRole);
				lua_pushvalue(L, -1);
				lua_replace(L, ROLE);
			}
			else if (!strcmp(key, "category") && lua_istable(L, -1))
			{
				TextsGiven(L, key, IsCategory);
				lua_pushvalue(L, -1);
				lua_replace(L, CATEGORY);
			}
			else if (!strcmp(key, "name") && !lua_istable(L, -1)) FilterText(L, key, f.name);
			else if (!FilterField(L, key, &f, u))
			{   /* the types' own fields: a filter of Game.UnitInfo's */
				lua_pushvalue(L, -2);
				lua_pushvalue(L, -2);
				lua_rawset(L, INFO);
				info = 1;
			}
			lua_pop(L, 1);
		}
	}
	if (f.within >= 0 && !f.near_) return luaL_error(L, "a filter's within goes with near: near = self");
	if (info)
	{
		if (!G->facts.unitInfo) return luaL_error(L, "filter: the mod's units are not known here");
		LcInfoFits(L, &G->facts, INFO, NULL);
	}
	GAME(count = G->units(u->id, &f, ids, room));
	if (count > room)
	{   /* more than most players have: again, with room for all */
		room = count;
		ids = (int *)lua_newuserdata(L, (size_t)room * sizeof *ids);
		GAME(count = G->units(u->id, &f, ids, room));
	}
	if (count > room) count = room;
	for (i = 0; i < count && !u->gone; i++)
	{
		char hardpoint[32];
		if (host && HostOf(u, ids[i]) != host) continue;
		if (!lua_isnil(L, ROLE))
		{
			const char *role = RoleOf(u, ids[i], hardpoint);
			if (!role || !AmongTexts(L, ROLE, role)) continue;
		}
		if (!lua_isnil(L, CATEGORY))
		{
			UgFilter one;
			int k, is = 0;
			memset(&one, 0, sizeof one);
			one.within = -1;
			one.owners = UG_OWNER_ME | UG_OWNER_ALLY | UG_OWNER_ENEMY;
			for (k = 1; k <= (int)lua_objlen(L, CATEGORY) && !is; k++)
			{
				lua_rawgeti(L, CATEGORY, k);
				Copy(one.category, sizeof one.category, lua_tostring(L, -1));
				lua_pop(L, 1);
				GAME(is = G->passes(u->id, ids[i], &one));
			}
			if (!is) continue;
		}
		if (info && !TypeFits(L, u, ids[i], INFO, KNOWN)) continue;
		ids[n++] = ids[i];
	}
	PushUnits(L, u, ids, n);
	return 1;
}

/* Game.UnitInfo(name [, filter]) --> the facts of a unit type; Game.UnitInfo(filter [, sort]) --> a list of them */
static int T_UnitInfo(lua_State *L)
{
	if (!G->facts.unitInfo) return 0;
	if (lua_type(L, 1) == LUA_TSTRING && lua_isnoneornil(L, 2)) return PushInfoOf(L, lua_tostring(L, 1));      /* the table unit.info is */
	return LcUnitInfoCall(L, &G->facts);
}


static int T_Log(lua_State *L)
{
	const Kind *k = s_loading ? s_loading : s_unit ? s_unit->kind : NULL;
	Log("[Units] %s: %s", k ? k->name : "", LcLine(L));
	return 0;
}

static const luaL_Reg LIBRARY[] = {
	{ "UnitScript", T_UnitScript }, { "Pieces", T_Pieces }, { "PieceList", T_PieceList }, { "Include", T_Include },
	{ "Random", T_Random }, { "Log", T_Log }, { "GroundHeight", T_GroundHeight }, { "Unit", T_Unit }, { "Units", T_Units },
	{ "UnitInfo", T_UnitInfo }, { "WeaponInfo", T_WeaponInfo }, { "Player", T_Player }, { "Players", T_Players },
	{ NULL, NULL } };

/* Game.time, Game.paused and Game.waterLevel. A unit's script runs only while the game does. */
static const char *const GAME_FIELDS[] = { "time", "paused", "waterLevel", NULL };
static int GameField(lua_State *L)
{
	const char *key = lua_type(L, 2) == LUA_TSTRING ? lua_tostring(L, 2) : "";
	int i;
	for (i = 0; GAME_FIELDS[i]; i++) if (!strcmp(GAME_FIELDS[i], key)) return i;
	return -1;
}
static int GameIndex(lua_State *L)
{
	double v;
	switch (GameField(L))
	{
	case 0: GAME(v = G->gameTime()); lua_pushnumber(L, v); return 1;
	case 1: lua_pushboolean(L, 0); return 1;
	case 2: GAME(v = G->waterLevel()); lua_pushnumber(L, v); return 1;
	default: return 0;
	}
}
static int GameNew(lua_State *L)
{
	const int f = GameField(L);
	if (f >= 0) return luaL_error(L, "Game.%s is the game's: a script reads it", GAME_FIELDS[f]);
	lua_settop(L, 3);
	lua_rawset(L, 1);
	return 0;
}

/* What is written in Lua. It is given the table of the units' threads, the units' functions and Game.
   coroutine.resume: a unit's thread is the host's to run; resumed by a script it would run outside
   its slot, and the host would then resume what is no longer as it left it. */
static const char PRELUDE[] =
	"local owned, methods, Game = ...\n"
	"local Sleep, resume, error = methods.Sleep, coroutine.resume, error\n"
	"function coroutine.resume(thread, ...)\n"
	"	if owned[thread] then error('a thread of a unit is run by the game: Start, Stop and Signal are what a script has for it', 2) end\n"
	"	return resume(thread, ...)\n"
	"end\n"
	"function methods:WaitUntil(test, seconds)\n"
	"	local limit = seconds and Game.time + seconds\n"
	"	while true do\n"
	"		if test() then return true end\n"
	"		if limit and Game.time >= limit then return false end\n"
	"		Sleep(self, 0)\n"
	"	end\n"
	"end\n";

static int OtherText(lua_State *L)
{
	lua_pushfstring(L, "unit %d", ((const Other *)lua_touserdata(L, 1))->id);
	return 1;
}

static int OtherEqual(lua_State *L)
{
	lua_pushboolean(L, IsOther(L, 1) && IsOther(L, 2) && ((const Other *)lua_touserdata(L, 1))->id == ((const Other *)lua_touserdata(L, 2))->id);
	return 1;
}

/* A unit a script holds: its functions (upvalue 1), its number always, and its fields (2), read when
   they are asked for. */
static int OtherIndex(lua_State *L)
{
	const Other *o = (const Other *)lua_touserdata(L, 1);
	int f;
	lua_pushvalue(L, 2);
	lua_rawget(L, lua_upvalueindex(1));
	if (!lua_isnil(L, -1)) return 1;
	lua_pop(L, 1);
	f = FieldAt(L, 2);
	if (f < 0) return 0;
	if (f == FD_ID) { lua_pushinteger(L, o->id); return 1; }
	if (o->gone)
	{
		if (f == FD_PROGRESS) { lua_pushnumber(L, o->progress); return 1; }
		if (f == FD_NAME)
		{
			LcUnit was;
			memset(&was, 0, sizeof was);
			Copy(was.name, sizeof was.name, o->name);
			return LcUnitField(L, &was, "name");
		}
		return f == FD_INFO ? PushInfoOf(L, o->name) : 0;
	}
	if (!s_unit || s_unit->gone) return 0;
	return PushField(L, s_unit, o->id, f);
}

static int OtherNew(lua_State *L)
{
	const int f = FieldAt(L, 1);
	if (f >= 0) return FieldError(L, f);
	return luaL_error(L, "a script keeps nothing in another unit's value: a table of its own does, under unit.id");
}

static int PieceText(lua_State *L)
{
	const Piece *p = (const Piece *)lua_touserdata(L, 1);
	const Kind *k = p && p->kind >= 1 && p->kind <= s_kindCount ? s_kinds[p->kind - 1] : NULL;
	if (k && p->index < k->pieceCount) lua_pushstring(L, k->pieceNames[p->index]);
	else lua_pushliteral(L, "piece");
	return 1;
}

static void Lock(lua_State *L)                  /* the metatable on top: scripts neither see nor replace it */
{
	lua_pushboolean(L, 0);
	lua_setfield(L, -2, "__metatable");
}

/* A table whose keys do not keep what they are, in the registry. */
static int WeakKeys(lua_State *L)
{
	lua_newtable(L);
	lua_newtable(L);
	lua_pushliteral(L, "k");
	lua_setfield(L, -2, "__mode");
	lua_setmetatable(L, -2);
	return luaL_ref(L, LUA_REGISTRYINDEX);
}

/* A metatable no script sees, pushed: how its values are read and written, and what text they are.
   The functions' upvalues are on top and are taken: first `reads` of index, then `writes` of set. */
static void NewMeta(lua_State *L, lua_CFunction index, int reads, lua_CFunction set, int writes, lua_CFunction text)
{
	lua_pushcclosure(L, set, writes);
	lua_insert(L, -(reads + 1));
	lua_pushcclosure(L, index, reads);          /* set index */
	lua_newtable(L);
	lua_insert(L, -3);                          /* meta set index */
	lua_setfield(L, -3, "__index");
	lua_setfield(L, -2, "__newindex");
	if (text) { lua_pushcfunction(L, text); lua_setfield(L, -2, "__tostring"); }
	Lock(L);
}
/* The state's own globals are the pattern every file's are copied from; no script sees them. */
static int Prepare(lua_State *L)
{
	static const char *const gone[] = { "getfenv", "setfenv", "_G" };
	int i;
	LcOpenLibraries(L);
	LcPushXpcall(L);
	s_xpcall = luaL_ref(L, LUA_REGISTRYINDEX);
	for (i = 0; i < 3; i++) { lua_pushnil(L); lua_setglobal(L, gone[i]); }
	lua_pushliteral(L, "");
	if (lua_getmetatable(L, -1)) { Lock(L); lua_pop(L, 1); }
	lua_pop(L, 1);

	lua_newtable(L);
	for (i = 0; METHODS[i].name; i++) { lua_pushcfunction(L, METHODS[i].func); lua_setfield(L, -2, METHODS[i].name); }
	s_methods = luaL_ref(L, LUA_REGISTRYINDEX);
	lua_newtable(L);
	for (i = 0; i < FD_COUNT; i++) { lua_pushinteger(L, i + 1); lua_setfield(L, -2, FIELDS[i].name); }
	s_fields = luaL_ref(L, LUA_REGISTRYINDEX);

	lua_newtable(L);
	for (i = 0; LIBRARY[i].name; i++) { lua_pushcfunction(L, LIBRARY[i].func); lua_setfield(L, -2, LIBRARY[i].name); }
	NewMeta(L, GameIndex, 0, GameNew, 0, NULL);
	lua_setmetatable(L, -2);
	lua_setglobal(L, "Game");
	lua_pushcfunction(L, T_Log);
	lua_setglobal(L, "print");
	s_owned = WeakKeys(L);                      /* a unit's thread -> true, for as long as a script holds it */
	if (luaL_loadbuffer(L, PRELUDE, sizeof PRELUDE - 1, "=Game")) return lua_error(L);
	lua_rawgeti(L, LUA_REGISTRYINDEX, s_owned);
	lua_rawgeti(L, LUA_REGISTRYINDEX, s_methods);
	lua_getglobal(L, "Game");
	lua_call(L, 3, 0);

	s_selves = WeakKeys(L);                     /* a unit's table -> the unit, while the unit lives */
	s_weaponOf = WeakKeys(L);
	lua_newtable(L);
	lua_pushcfunction(L, PieceText);
	lua_setfield(L, -2, "__tostring");
	Lock(L);
	s_pieceMeta = luaL_ref(L, LUA_REGISTRYINDEX);

	lua_newtable(L);
	luaL_register(L, NULL, UNIT);
	lua_rawgeti(L, LUA_REGISTRYINDEX, s_fields);
	lua_pushvalue(L, -1);
	NewMeta(L, OtherIndex, 2, OtherNew, 1, OtherText);
	lua_pushcfunction(L, OtherEqual);
	lua_setfield(L, -2, "__eq");
	s_otherMeta = luaL_ref(L, LUA_REGISTRYINDEX);
	lua_pushliteral(L, "a player's values are the game's: a script reads them");
	NewMeta(L, PlayerIndex, 0, ReadOnly, 1, PlayerText);
	lua_pushcfunction(L, PlayerEqual);
	lua_setfield(L, -2, "__eq");
	s_playerMeta = luaL_ref(L, LUA_REGISTRYINDEX);
	lua_pushliteral(L, "a shared value is set with self:SetShared(name, value)");
	NewMeta(L, SharedIndex, 0, ReadOnly, 1, NULL);
	s_sharedMeta = luaL_ref(L, LUA_REGISTRYINDEX);
	lua_pushliteral(L, "a value of the unit's menu is set with self:SetMenu(name, value)");
	NewMeta(L, MenuIndex, 0, ReadOnly, 1, NULL);
	s_menuMeta = luaL_ref(L, LUA_REGISTRYINDEX);
	lua_newtable(L);
	Lock(L);
	s_listMeta = luaL_ref(L, LUA_REGISTRYINDEX);
	lua_newtable(L);
	luaL_register(L, NULL, WEAPON);
	NewMeta(L, WeaponIndex, 1, WeaponNew, 0, NULL);
	s_weaponMeta = luaL_ref(L, LUA_REGISTRYINDEX);
	lua_newtable(L);
	s_weaponInfos = luaL_ref(L, LUA_REGISTRYINDEX);
	lua_newtable(L);
	s_unitInfos = luaL_ref(L, LUA_REGISTRYINDEX);
	lua_newtable(L);
	s_shared = luaL_ref(L, LUA_REGISTRYINDEX);
	return 0;
}

/* ---------------------------------------------------------------------------------- kinds */

/* A file's own globals: a copy of the pattern, and of each library in it. */
static void PushEnv(lua_State *L)
{
	lua_newtable(L);
	lua_pushnil(L);
	while (lua_next(L, LUA_GLOBALSINDEX))
	{
		if (lua_istable(L, -1))
		{
			lua_newtable(L);
			lua_pushnil(L);
			while (lua_next(L, -3))
			{
				lua_pushvalue(L, -2);
				lua_insert(L, -2);
				lua_rawset(L, -4);
			}
			if (lua_getmetatable(L, -2)) lua_setmetatable(L, -2);     /* Game's fields */
			lua_remove(L, -2);
		}
		lua_pushvalue(L, -2);
		lua_insert(L, -2);
		lua_rawset(L, -4);
	}
	lua_pushvalue(L, -1);
	lua_setfield(L, -2, "_G");
}

static void PushPieces(lua_State *L, const Kind *k)
{
	int i;
	lua_createtable(L, k->pieceCount, k->pieceCount);
	for (i = 0; i < k->pieceCount; i++)
	{
		char low[64];
		size_t c;
		Piece *p = (Piece *)lua_newuserdata(L, sizeof(Piece));
		p->kind = k->number;
		p->index = i;
		lua_rawgeti(L, LUA_REGISTRYINDEX, s_pieceMeta);
		lua_setmetatable(L, -2);
		lua_pushvalue(L, -1);
		lua_rawseti(L, -3, i + 1);
		for (c = 0; c < sizeof low - 1 && k->pieceNames[i][c]; c++)
			low[c] = (k->pieceNames[i][c] >= 'A' && k->pieceNames[i][c] <= 'Z') ? k->pieceNames[i][c] + 32 : k->pieceNames[i][c];
		low[c] = 0;
		lua_getfield(L, -2, low);
		if (lua_isnil(L, -1))
		{   /* of two pieces with one name, the first */
			lua_pop(L, 1);
			lua_setfield(L, -2, low);
		}
		else lua_pop(L, 2);
	}
}

typedef struct Loading
{
	Kind *k; const void *data; size_t size; int env, script, meta, asks;
	Hardpoint hard[UG_HARDPOINTS]; int hardCount;
	Form forms[UG_FORMS]; int formCount;
} Loading;

/* The value on top, the setting `key` of a hardpoint: yes or no. `is` when a script cannot say otherwise. */
static int YesNo(lua_State *L, const char *of, const char *key, int is, int may, const char *holds)
{
	int yes;
	if (lua_type(L, -1) != LUA_TBOOLEAN) luaL_error(L, "%s: %s is true or false", of, key);
	yes = lua_toboolean(L, -1);
	if (yes != is && !may) luaL_error(L, "%s: %s = %s does not go with holds = \"%s\"", of, key, yes ? "true" : "false", holds);
	return yes;
}

static void TypeTaken(lua_State *L, const char *of, Hardpoint *h)
{
	size_t n = 0;
	const char *type = lua_type(L, -1) == LUA_TSTRING ? lua_tolstring(L, -1, &n) : NULL;
	if (!type || n < 1 || n >= sizeof h->accepts[0] || memchr(type, 0, n)) luaL_error(L, "%s: takes is a list of units' names", of);
	if (h->acceptCount == UG_ACCEPTS) luaL_error(L, "%s takes %d units' names at most", of, UG_ACCEPTS);
	Copy(h->accepts[h->acceptCount++], sizeof h->accepts[0], type);
}

/* One hardpoint's table, on top: what it holds, which fills in the rest, and the settings it says. */
static void ReadSettings(lua_State *L, const char *of, Hardpoint *h)
{
	const int at = lua_gettop(L);
	const struct Holds *w;
	const char *word;
	int i;
	if (!lua_istable(L, at)) luaL_error(L, "%s is a table: { holds = \"extension\", takes = { units' names } }", of);
	lua_getfield(L, at, "holds");
	word = lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : "";
	for (h->holds = 1; h->holds < HOLDS_COUNT && strcmp(HOLDS[h->holds].name, word); h->holds++) {}
	if (h->holds == HOLDS_COUNT) luaL_error(L, "%s: holds is \"build\", \"extension\", \"drone\", \"aircraft\" or \"passenger\"", of);
	lua_pop(L, 1);
	w = &HOLDS[h->holds];
	h->fights = w->fights;
	h->targetable = w->targetable;
	h->bar = h->range = -1;
	lua_pushnil(L);
	while (lua_next(L, at))
	{
		const char *key = lua_type(L, -2) == LUA_TSTRING ? lua_tostring(L, -2) : "";
		if (!strcmp(key, "holds")) {}
		else if (!strcmp(key, "takes"))
		{
			if (!w->takes) luaL_error(L, "%s: takes does not go with holds = \"%s\"", of, w->name);
			if (lua_istable(L, -1))
				for (i = 1; i <= (int)lua_objlen(L, -1); i++) { lua_rawgeti(L, -1, i); TypeTaken(L, of, h); lua_pop(L, 1); }
			else TypeTaken(L, of, h);
			if (!h->acceptCount) luaL_error(L, "%s: takes is a list of units' names", of);
		}
		else if (!strcmp(key, "fights")) h->fights = YesNo(L, of, key, w->fights, w->mayFights, w->name);
		else if (!strcmp(key, "targetable")) h->targetable = YesNo(L, of, key, w->targetable, w->mayTargetable, w->name);
		else if (!strcmp(key, "repairs")) h->repairs = YesNo(L, of, key, 0, w->mayRepair, w->name);
		else if (!strcmp(key, "healthBar")) h->bar = YesNo(L, of, key, 1, 1, w->name);
		else if (!strcmp(key, "commands"))
		{
			if (lua_type(L, -1) != LUA_TSTRING || strcmp(lua_tostring(L, -1), w->commands)) luaL_error(L, "%s: commands is \"%s\" with holds = \"%s\"", of, w->commands, w->name);
		}
		else if (!strcmp(key, "range"))
		{
			if (!w->away) luaL_error(L, "%s: range does not go with holds = \"%s\"", of, w->name);
			if (lua_type(L, -1) != LUA_TNUMBER || !(lua_tonumber(L, -1) >= 1 && lua_tonumber(L, -1) <= 65535)) luaL_error(L, "%s: range is a number of map pixels, 1 to 65535", of);
			h->range = (int)lua_tonumber(L, -1);
		}
		else if (!strcmp(key, "orphans"))
		{
			const char *say = lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : "";
			if (!w->away) luaL_error(L, "%s: orphans does not go with holds = \"%s\"", of, w->name);
			if (strcmp(say, "die") && strcmp(say, "stay")) luaL_error(L, "%s: orphans is \"die\" or \"stay\"", of);
			h->stay = *say == 's';
		}
		else luaL_error(L, "%s has the settings holds, takes, range, commands, fights, targetable, healthBar, repairs and orphans, and no %s", of, *key ? key : luaL_typename(L, -2));
		lua_pop(L, 1);
	}
	if (w->takes == 2 && !h->acceptCount) luaL_error(L, "%s: holds = \"%s\" needs takes, a list of units' names", of, w->name);
}

/* script.hardpoints of the file just run: { name = { holds = , ... } }, a name being a piece's name,
   or a piece itself as the key. Kept in the order of the model's pieces. */
static void ReadHardpoints(lua_State *L, Loading *l, int script)
{
	Kind *k = l->k;
	int i, j, n;
	l->hardCount = 0;
	lua_getfield(L, script, "hardpoints");
	if (lua_isnil(L, -1)) { lua_pop(L, 1); return; }
	if (!lua_istable(L, -1)) luaL_error(L, "script.hardpoints is a table: { piece's name = { holds = \"extension\", takes = { units' names } } }");
	lua_pushnil(L);
	while (lua_next(L, -2))
	{
		Hardpoint *h;
		int piece;
		const char *name;
		if (lua_type(L, -2) == LUA_TSTRING)
		{
			name = lua_tostring(L, -2);
			PushPiece(L, k, name);
			piece = ((const Piece *)lua_touserdata(L, -1))->index;
			lua_pop(L, 1);
		}
		else if ((piece = OwnPiece(L, lua_gettop(L) - 1, k)) >= 0) name = k->pieceNames[piece];
		else { luaL_error(L, "script.hardpoints: a key is a piece's name, or a piece"); return; }
		if (strlen(name) >= sizeof h->name) luaL_error(L, "script.hardpoints: the name %s is too long", name);
		if (piece >= 127) luaL_error(L, "script.hardpoints: %s is not one of the model's first 127 pieces", name);
		for (i = 0; i < l->hardCount; i++)
			if (l->hard[i].piece == piece) luaL_error(L, "script.hardpoints names the piece %s twice", name);
		if (l->hardCount >= UG_HARDPOINTS) luaL_error(L, "script.hardpoints: a unit has %d hardpoints at most", UG_HARDPOINTS);
		for (i = l->hardCount; i > 0 && l->hard[i - 1].piece > piece; i--) l->hard[i] = l->hard[i - 1];
		h = &l->hard[i];
		memset(h, 0, sizeof *h);
		h->piece = piece;
		Copy(h->name, sizeof h->name, name);
		l->hardCount++;
		lua_pushfstring(L, "script.hardpoints: %s", h->name);
		lua_insert(L, -2);                      /* key of settings */
		ReadSettings(L, lua_tostring(L, -2), h);
		lua_pop(L, 2);
	}
	lua_pop(L, 1);
	/* a drone is under the settings of the docks that take its type, wherever it is: they agree */
	for (i = 0; i < l->hardCount; i++)
		for (j = 0; j < i; j++)
		{
			const Hardpoint *a = &l->hard[i], *b = &l->hard[j];
			if (a->holds != UG_HOLDS_DRONE || b->holds != UG_HOLDS_DRONE || (a->range == b->range && a->stay == b->stay)) continue;
			for (n = 0; n < a->acceptCount; n++)
				if (Takes(b, a->accepts[n])) luaL_error(L, "script.hardpoints: %s and %s take the same drone %s, and must say the same range and orphans", b->name, a->name, a->accepts[n]);
		}
}

/* script.forms of the file just run: { name = { unit = "NAME", seconds = } }. Kept in the order of
   the names, which every machine has the same. */
static void ReadForms(lua_State *L, Loading *l, int script)
{
	int i;
	l->formCount = 0;
	lua_getfield(L, script, "forms");
	if (lua_isnil(L, -1)) { lua_pop(L, 1); return; }
	if (!lua_istable(L, -1)) luaL_error(L, "script.forms is a table: { sea = { unit = \"a unit's name\", seconds = 2 } }");
	lua_pushnil(L);
	while (lua_next(L, -2))
	{
		Form f;
		size_t n = 0;
		const char *name = lua_type(L, -2) == LUA_TSTRING ? lua_tolstring(L, -2, &n) : NULL;
		memset(&f, 0, sizeof f);
		f.seconds = 1;
		if (!name || n < 1 || n >= sizeof f.name || memchr(name, 0, n)) { luaL_error(L, "script.forms: a key is a form's name, of 31 characters at most"); return; }
		Copy(f.name, sizeof f.name, name);
		if (!lua_istable(L, -1)) luaL_error(L, "script.forms: %s is a table: { unit = \"a unit's name\", seconds = 2 }", f.name);
		lua_pushnil(L);
		while (lua_next(L, -2))
		{
			const char *key = lua_type(L, -2) == LUA_TSTRING ? lua_tostring(L, -2) : "";
			if (!strcmp(key, "unit"))
			{
				const char *unit = lua_type(L, -1) == LUA_TSTRING ? lua_tolstring(L, -1, &n) : NULL;
				if (!unit || n < 1 || n >= sizeof f.unit || memchr(unit, 0, n)) luaL_error(L, "script.forms: %s: unit is a unit's name", f.name);
				Copy(f.unit, sizeof f.unit, unit);
			}
			else if (!strcmp(key, "seconds"))
			{
				f.seconds = lua_type(L, -1) == LUA_TNUMBER ? lua_tonumber(L, -1) : -1;
				if (!(f.seconds >= 0 && f.seconds <= 60)) luaL_error(L, "script.forms: %s: seconds is a number, 0 to 60", f.name);
			}
			else luaL_error(L, "script.forms: %s has the settings unit and seconds, and no %s", f.name, *key ? key : luaL_typename(L, -2));
			lua_pop(L, 1);
		}
		if (!*f.unit) luaL_error(L, "script.forms: %s needs unit, a unit's name", f.name);
		for (i = 0; i < l->formCount; i++)
			if (!_stricmp(l->forms[i].unit, f.unit)) luaL_error(L, "script.forms: %s and %s are the same unit %s", l->forms[i].name, f.name, f.unit);
		if (l->formCount >= UG_FORMS) luaL_error(L, "script.forms: a unit has %d forms at most", UG_FORMS);
		for (i = l->formCount++; i > 0 && strcmp(l->forms[i - 1].name, f.name) > 0; i--) l->forms[i] = l->forms[i - 1];
		l->forms[i] = f;
		lua_pop(L, 1);
	}
	lua_pop(L, 1);
}

/* What answers a question with a piece can be the piece itself, or a list of them that take turns. */
static void ReadAnswers(lua_State *L, const Kind *k, int script)
{
	static const char *const NAMES[] = { "AimFrom", "FireFrom", "NanoFrom", "SweetSpot" };
	int i, n;
	for (i = 0; i < 4; i++)
	{
		lua_getfield(L, script, NAMES[i]);
		if (!lua_isnil(L, -1) && !lua_isfunction(L, -1))
		{
			int good = OwnPiece(L, lua_gettop(L), k) >= 0;
			if (lua_istable(L, -1))
			{
				const int count = (int)lua_objlen(L, -1);
				good = count > 0;
				for (n = 1; n <= count && good; n++) { lua_rawgeti(L, -1, n); good = OwnPiece(L, lua_gettop(L), k) >= 0; lua_pop(L, 1); }
			}
			if (!good) luaL_error(L, "script.%s is a function, a piece, or a list of pieces", NAMES[i]);
		}
		lua_pop(L, 1);
	}
}

/* No name of a field, of a unit or of a weapon, is the script's to use: it would hide what the game tells. */
static void ReadNames(lua_State *L, int script)
{
	int f, i, w;
	for (f = 0; f < FD_COUNT; f++)
	{
		if (f == FD_WEAPONS) continue;
		lua_pushstring(L, FIELDS[f].name);
		lua_rawget(L, script);
		if (!lua_isnil(L, -1)) luaL_error(L, "script.%s has the name of a unit's field, which the game tells: give it another", FIELDS[f].name);
		lua_pop(L, 1);
	}
	lua_getfield(L, script, "weapons");
	for (w = 1; lua_istable(L, -1) && w <= (int)lua_objlen(L, -1); w++)
	{
		lua_rawgeti(L, -1, w);
		for (i = 0; lua_istable(L, -1) && WEAPON_FIELDS[i]; i++)
		{
			lua_getfield(L, -1, WEAPON_FIELDS[i]);
			if (!lua_isnil(L, -1)) luaL_error(L, "script.weapons: %s has the name of a weapon's field, which the game tells: give it another", WEAPON_FIELDS[i]);
			lua_pop(L, 1);
		}
		lua_pop(L, 1);
	}
	lua_pop(L, 1);
}

/* The callbacks the game or the host looks for before it asks. With UnitFinished, what the unit
   builds to be let go stays on its piece until Detach. Any aim of its own counts, by our name or one
   of COB's: AimWeapon4 to 16 are asked below. */
static const struct Callback { const char *name; int has; } CALLBACKS[] = {
	{ "UnitArrived", HAS_PADS }, { "UnitLeft", HAS_PADS }, { "UnitLost", HAS_PADS },
	{ "UnitBegun", HAS_BAYS }, { "UnitFinished", (int)HAS_BAYS | (int)UG_ASKS_DONE }, { "UnitCancelled", HAS_BAYS },
	{ "OrderChanged", HAS_ORDERS }, { "CanFire", UG_ASKS_FIRE }, { "Steer", UG_ASKS_STEER }, { "ChooseTarget", UG_ASKS_TARGET },
	{ "CanCallIn", UG_ASKS_CALLIN }, { "ChooseHardpoint", UG_ASKS_PLACE },
	{ "Aim", UG_ASKS_AIM }, { "AimPrimary", UG_ASKS_AIM }, { "AimSecondary", UG_ASKS_AIM }, { "AimTertiary", UG_ASKS_AIM } };

/* Whether the table on top has a function of that name. */
static int Has(lua_State *L, const char *name)
{
	int is;
	lua_getfield(L, -1, name);
	is = lua_isfunction(L, -1);
	lua_pop(L, 1);
	return is;
}

/* The file run in globals of its own, and the kind's three tables made of it. */
static int LoadBody(lua_State *L)
{
	Loading *l = (Loading *)lua_touserdata(L, 1);
	Kind *k = l->k;
	char path[64];
	int bad, i;
	lua_settop(L, 0);
	if (k->pieces == LUA_NOREF)
	{
		PushPieces(L, k);
		k->pieces = luaL_ref(L, LUA_REGISTRYINDEX);
	}
	PushEnv(L);
	lua_pushvalue(L, -1);
	l->env = s_loadEnv = luaL_ref(L, LUA_REGISTRYINDEX);
	_snprintf(path, sizeof path - 1, "scripts/%s.lua", k->name);
	path[sizeof path - 1] = 0;
	if (LcLoadText(L, l->data, l->size, path)) return lua_error(L);
	lua_pushvalue(L, 1);
	lua_setfenv(L, -2);
	{   /* the file's own errors keep their traceback */
		const int handler = lua_gettop(L);
		lua_pushcfunction(L, LcTraceback);
		lua_insert(L, handler);
		Arm(L);
		bad = lua_pcall(L, 0, 0, handler);
		if (bad) return lua_error(L);
	}
	if (s_loadScript == LUA_NOREF) return luaL_error(L, "the file never called Game.UnitScript");
	l->script = s_loadScript;
	s_loadScript = LUA_NOREF;

	lua_rawgeti(L, LUA_REGISTRYINDEX, l->script);       /* script: what it lacks, the methods have */
	l->asks = 0;
	for (i = 0; i < (int)(sizeof CALLBACKS / sizeof CALLBACKS[0]); i++)
		if (Has(L, CALLBACKS[i].name)) l->asks |= CALLBACKS[i].has;
	for (i = 4; i <= UG_WEAPONS; i++)
	{
		char aim[16];
		sprintf(aim, "AimWeapon%d", i);
		if (Has(L, aim)) l->asks |= UG_ASKS_AIM;
	}
	ReadNames(L, lua_gettop(L));
	ReadAnswers(L, k, lua_gettop(L));
	ReadHardpoints(L, l, lua_gettop(L));
	ReadForms(L, l, lua_gettop(L));
	for (i = 0; i < l->hardCount; i++)
		l->asks |= (l->hard[i].holds == UG_HOLDS_EXTENSION ? UG_ASKS_HARD : 0) | (BuiltOn(&l->hard[i]) ? UG_ASKS_BUILD : 0);
	lua_newtable(L);
	lua_rawgeti(L, LUA_REGISTRYINDEX, s_methods);
	lua_setfield(L, -2, "__index");
	Lock(L);
	lua_setmetatable(L, -2);
	lua_rawgeti(L, LUA_REGISTRYINDEX, s_methods);       /* a unit: script methods fields fields */
	lua_rawgeti(L, LUA_REGISTRYINDEX, s_fields);
	lua_pushvalue(L, -1);
	NewMeta(L, SelfIndex, 3, SelfNew, 1, SelfText);
	l->meta = luaL_ref(L, LUA_REGISTRYINDEX);
	return 0;
}

/* Reads and runs the kind's file. 1: l holds the new tables. 0: it failed, which is said. */
static int LoadFile(Kind *k, Loading *l, void *data, size_t size)
{
	int ok;
	l->k = k;
	l->data = data;
	l->size = size;
	l->env = l->script = l->meta = LUA_NOREF;
	s_loading = k;
	s_including = 0;
	s_loadScript = LUA_NOREF;
	ok = Protected(LoadBody, l, k);
	s_loading = NULL;
	if (!ok || l->meta == LUA_NOREF)
	{
		Unref(&s_loadScript);
		Unref(&l->env);
		Unref(&l->script);
		Unref(&l->meta);
		return 0;
	}
	return 1;
}

static void *ReadKind(const char *name, size_t *size)
{
	char path[64];
	_snprintf(path, sizeof path - 1, "scripts/%s.lua", name);
	path[sizeof path - 1] = 0;
	return G->read(path, size);
}

static Kind *KindOf(int kind) { return kind >= 1 && kind <= s_kindCount ? s_kinds[kind - 1] : NULL; }

/* What a file's load found becomes the kind's, in the place of what it had. */
static void Adopt(Kind *k, const Loading *l)
{
	int i;
	Unref(&k->env);
	Unref(&k->script);
	Unref(&k->meta);
	k->env = l->env;
	k->script = l->script;
	k->meta = l->meta;
	k->asks = l->asks;
	free(k->hard);
	k->hardCount = 0;
	k->hard = l->hardCount ? (Hardpoint *)malloc((size_t)l->hardCount * sizeof *k->hard) : NULL;
	if (k->hard)
	{
		memcpy(k->hard, l->hard, (size_t)l->hardCount * sizeof *k->hard);
		k->hardCount = l->hardCount;
	}
	else if (l->hardCount) k->asks &= ~(UG_ASKS_HARD | UG_ASKS_BUILD | UG_ASKS_PLACE);
	free(k->forms);
	k->formCount = 0;
	k->forms = l->formCount ? (Form *)malloc((size_t)l->formCount * sizeof *k->forms) : NULL;
	if (k->forms)
	{
		memcpy(k->forms, l->forms, (size_t)l->formCount * sizeof *k->forms);
		k->formCount = l->formCount;
	}
	k->state = K_RUNS;
	/* Each form's unit runs this script, also one made or loaded as that form. */
	for (i = 0; i < k->formCount; i++)
	{
		Form *f = &k->forms[i];
		char why[UG_WHY], text[UG_WHY + 128];
		why[0] = 0;
		GAME(f->runs = G->form(k->number, k->name, f->unit, why) != 0);
		why[sizeof why - 1] = 0;
		if (f->runs) continue;
		_snprintf(text, sizeof text - 1, "script.forms: %s cannot be %s: %s", f->name, f->unit, why[0] ? why : "the game does not take it");
		text[sizeof text - 1] = 0;
		Report(k, text);
	}
}

static void FreeKindNames(Kind *k)
{
	int i;
	for (i = 0; k->pieceNames && i < k->pieceCount; i++) free(k->pieceNames[i]);
	free(k->pieceNames);
	k->pieceNames = NULL;
}

int UG UgHostLoadKind(const char *name, const char *const *pieces, int count)
{
	Kind *k;
	size_t size = 0;
	void *data;
	int i, slot = -1;
	if (!s_L || !name || !*name || strlen(name) >= sizeof k->name || count < 0) return 0;
	data = ReadKind(name, &size);
	if (!data) return 0;
	for (i = 0; i < s_kindCount && slot < 0; i++)
		if (!s_kinds[i]) slot = i;
	if (slot < 0 && s_kindCount < MAX_KINDS) slot = s_kindCount;
	k = slot < 0 ? NULL : (Kind *)calloc(1, sizeof *k);
	if (k) k->pieceNames = (char **)calloc(count ? count : 1, sizeof(char *));
	if (!k || !k->pieceNames)
	{
		G->release(data);
		free(k);
		Log("[Units] %s: no room or memory for one more unit kind", name);
		return 0;
	}
	Copy(k->name, sizeof k->name, name);
	k->number = slot + 1;
	k->holders = 1;
	k->env = k->script = k->meta = k->pieces = LUA_NOREF;
	k->pieceCount = count;
	for (i = 0; i < count; i++)
	{
		k->pieceNames[i] = _strdup(pieces[i] ? pieces[i] : "");
		if (!k->pieceNames[i]) { k->pieceCount = i; break; }
	}
	s_kinds[slot] = k;
	if (slot == s_kindCount) s_kindCount++;
	k->data = data;
	k->size = size;
	return k->number;
}

int UG UgHostRunKind(int kind)
{
	Kind *k = KindOf(kind);
	Loading l;
	if (k && k->data)
	{
		void *const data = k->data;
		k->data = NULL;
		if (LoadFile(k, &l, data, k->size)) Adopt(k, &l);
		G->release(data);
	}
	return UgHostKindRuns(kind);
}

int UG UgHostKindWaits(int from)
{
	int i;
	for (i = from - 1; i < s_kindCount; i++)
		if (s_kinds[i] && s_kinds[i]->data) return i + 1;
	return 0;
}

const char *UG UgHostKindName(int kind)
{
	const Kind *k = KindOf(kind);
	return k ? k->name : NULL;
}

int UG UgHostKindRuns(int kind)
{
	const Kind *k = KindOf(kind);
	return k && k->state == K_RUNS;
}

int UG UgHostKindAsks(int kind)
{
	const Kind *k = KindOf(kind);
	return k && k->state == K_RUNS ? k->asks & ASKS_GAME : 0;
}

/* ---------------------------------------------------------------------------------- units */

/* self.weapons: the unit's own copy of the script's list, each entry with its number. */
static void PushWeapons(lua_State *L, const UgUnit *u)
{
	int i, n;
	lua_newtable(L);
	lua_rawgeti(L, LUA_REGISTRYINDEX, u->kind->script);
	lua_pushliteral(L, "weapons");
	lua_rawget(L, -2);
	lua_remove(L, -2);
	n = lua_istable(L, -1) ? (int)lua_objlen(L, -1) : 0;
	for (i = 1; i <= n && i <= 64; i++)
	{
		lua_newtable(L);
		lua_rawgeti(L, -2, i);
		if (lua_istable(L, -1))
		{
			lua_pushnil(L);
			while (lua_next(L, -2))
			{
				lua_pushvalue(L, -2);
				lua_insert(L, -2);
				lua_rawset(L, -5);
			}
		}
		lua_pop(L, 1);
		lua_pushinteger(L, i);
		lua_setfield(L, -2, "index");
		MarkWeapon(L, u);
		lua_rawseti(L, -3, i);
	}
	lua_pop(L, 1);
}

/* What a unit's table has from the host: its weapons, which a script adds to. The rest of what the
   game tells are fields (SelfIndex). The table is on top. */
static void FillSelf(lua_State *L, UgUnit *u)
{
	lua_pushliteral(L, "weapons");
	PushWeapons(L, u);
	lua_rawset(L, -3);
	GAME(u->mine = G->mine(u->unit) != 0);
}

/* What of a unit's table is the game's to say: a saved game neither keeps it nor puts it back. */
static int Games(const char *name)
{
	int f;
	for (f = 0; f < FD_COUNT; f++) if (f != FD_WEAPONS && !strcmp(FIELDS[f].name, name)) return 1;
	return 0;
}

static int CreateBody(lua_State *L)
{
	UgUnit *u = (UgUnit *)lua_touserdata(L, 1);
	lua_newtable(L);
	FillSelf(L, u);
	lua_rawgeti(L, LUA_REGISTRYINDEX, u->kind->meta);
	lua_setmetatable(L, -2);
	lua_rawgeti(L, LUA_REGISTRYINDEX, s_selves);
	lua_pushvalue(L, -2);
	lua_pushlightuserdata(L, u);
	lua_rawset(L, -3);
	lua_pop(L, 1);
	u->self = luaL_ref(L, LUA_REGISTRYINDEX);
	return 0;
}

static int ArmBody(lua_State *L);

UgUnit *UG UgHostCreate(int kind, void *unit, int id)
{
	Kind *k = KindOf(kind);
	UgUnit *u;
	int i;
	if (!s_L || !k || k->state != K_RUNS) return NULL;
	u = (UgUnit *)calloc(1, sizeof *u);
	if (!u) return NULL;
	u->kind = k;
	u->unit = unit;
	u->id = id;
	u->self = LUA_NOREF;
	for (i = 0; i < UG_THREADS; i++) u->threads[i].ref = u->threads[i].tags = LUA_NOREF;
	if (!Protected(CreateBody, u, k) || u->self == LUA_NOREF)
	{
		free(u);
		return NULL;
	}
	u->next = k->units;
	if (k->units) k->units->prev = u;
	k->units = u;
	s_unitCount++;
	if ((unsigned)id < UG_UNIT_IDS) s_byId[id] = u;
	Protected(ArmBody, u, k);
	return u;
}

static void Release(UgUnit *u)
{
	lua_State *L = s_L;
	if ((unsigned)u->id < UG_UNIT_IDS && s_byId[u->id] == u) s_byId[u->id] = NULL;
	KillAll(u);
	DropTweens(u, -1, 0, 0);
	if (u->self != LUA_NOREF)
	{   /* the unit's table no longer leads to it */
		lua_rawgeti(L, LUA_REGISTRYINDEX, s_selves);
		lua_rawgeti(L, LUA_REGISTRYINDEX, u->self);
		lua_pushboolean(L, 0);
		lua_rawset(L, -3);
		lua_pop(L, 1);
		Unref(&u->self);
	}
	if (u->prev) u->prev->next = u->next;
	else if (u->kind->units == u) u->kind->units = u->next;
	if (u->next) u->next->prev = u->prev;
	u->next = u->prev = NULL;
	free(u->tweens);
	u->tweens = NULL;
	u->tweenCount = u->tweenRoom = 0;
	free(u->mounted);
	free(u->landed);
	free(u->building);
	u->mounted = NULL;
	u->landed = NULL;
	u->building = NULL;
	u->landedCount = u->buildingCount = 0;
	free(u->menu);
	u->menu = NULL;
	u->menuCount = 0;
	s_unitCount--;
	if (!u->entered) free(u);
	else u->gone = 1;                           /* a call of it runs still: freed when that returns */
}

void UG UgHostDestroy(UgUnit *u)
{
	if (u && s_L && !u->gone) Release(u);
}

static void Left(UgUnit *u)
{
	if (u->gone && !u->entered) free(u);
}

void UG UgHostHoldKind(int kind)
{
	Kind *k = KindOf(kind);
	if (k) k->holders++;
}

static void FreeKind(int kind)
{
	Kind *k = KindOf(kind);
	if (!k) return;
	while (k->units) Release(k->units);
	if (k->data) G->release(k->data);
	Unref(&k->env);
	Unref(&k->script);
	Unref(&k->meta);
	Unref(&k->pieces);
	FreeKindNames(k);
	free(k->hard);
	free(k->forms);
	s_kinds[kind - 1] = NULL;
	free(k);
}

int UG UgHostDropKind(int kind)
{
	Kind *k = KindOf(kind);
	if (!k || --k->holders > 0) return 0;
	FreeKind(kind);
	return 1;
}

double UG UgHostFormSeconds(const UgUnit *u, const char *unit)
{
	int i;
	for (i = 0; u && i < u->kind->formCount; i++)
		if (u->kind->forms[i].runs && !_stricmp(u->kind->forms[i].unit, unit)) return u->kind->forms[i].seconds;
	return -1;
}

/* ---------------------------------------------------------------------------------- the engine's calls */

/* script[name], if it is a function: left on the stack. */
static int PushCallback(lua_State *L, const Kind *k, const char *name)
{
	lua_rawgeti(L, LUA_REGISTRYINDEX, k->script);
	lua_pushstring(L, name);
	lua_rawget(L, -2);
	lua_remove(L, -2);
	if (lua_isfunction(L, -1)) return 1;
	lua_pop(L, 1);
	return 0;
}

static void PushSelf(lua_State *L, const UgUnit *u) { lua_rawgeti(L, LUA_REGISTRYINDEX, u->self); }

/* self.weapons[w], made if the script has taken it away. */
static void PushWeapon(lua_State *L, const UgUnit *u, int w)
{
	PushSelf(L, u);
	lua_pushliteral(L, "weapons");
	lua_rawget(L, -2);
	if (!lua_istable(L, -1))
	{
		lua_pop(L, 1);
		lua_newtable(L);
		lua_pushliteral(L, "weapons");
		lua_pushvalue(L, -2);
		lua_rawset(L, -4);
	}
	lua_rawgeti(L, -1, w);
	if (!lua_istable(L, -1))
	{
		lua_pop(L, 1);
		lua_newtable(L);
		lua_pushinteger(L, w);
		lua_setfield(L, -2, "index");
		lua_pushvalue(L, -1);
		lua_rawseti(L, -3, w);
	}
	if (lua_getmetatable(L, -1)) lua_pop(L, 1);
	else
	{   /* out of a saved game, or the script's own table: a weapon's all the same */
		MarkWeapon(L, u);
		lua_pushinteger(L, w);
		lua_setfield(L, -2, "index");
	}
	lua_remove(L, -2);
	lua_remove(L, -2);
}

/* What the engine starts, by the names it has for them (COB's), and the callback of ours each is. A
   script without ours is looked at for COB's, which gets the numbers COB's got. */
enum { S_PLAIN, S_AIM, S_FIRE, S_CLEARED, S_HIT, S_RELOAD, S_RATE, S_WATER, S_BUILD, S_WINDDIR, S_SPEED, S_DAMAGED, S_HEIGHT,
       S_PICKUP, S_DROP, S_KILLED };
static const struct Started { const char *cob, *lua; int how, weapon; } STARTED[] = {
	{ "Create", "Create", S_PLAIN, 0 },
	{ "Activate", "Activate", S_PLAIN, 0 }, { "Deactivate", "Deactivate", S_PLAIN, 0 },
	{ "StartMoving", "StartMoving", S_PLAIN, 0 }, { "StopMoving", "StopMoving", S_PLAIN, 0 },
	{ "AimPrimary", "Aim", S_AIM, 1 }, { "AimSecondary", "Aim", S_AIM, 2 }, { "AimTertiary", "Aim", S_AIM, 3 },
	{ "FirePrimary", "Fire", S_FIRE, 1 }, { "FireSecondary", "Fire", S_FIRE, 2 }, { "FireTertiary", "Fire", S_FIRE, 3 },
	{ "TargetCleared", "TargetLost", S_CLEARED, 0 },
	{ "RockUnit", "Rocked", S_HIT, -1 }, { "HitByWeapon", "Hit", S_HIT, 1 },
	{ "SetMaxReloadTime", "SetMaxReloadTime", S_RELOAD, 0 },
	{ "MoveRate1", "PaceChanged", S_RATE, 1 }, { "MoveRate2", "PaceChanged", S_RATE, 2 }, { "MoveRate3", "PaceChanged", S_RATE, 3 },
	{ "setSFXoccupy", "SurfaceChanged", S_WATER, 0 },
	{ "StartBuilding", "StartBuilding", S_BUILD, 0 }, { "StopBuilding", "StopBuilding", S_PLAIN, 0 },
	{ "SetDirection", "WindChanged", S_WINDDIR, 0 }, { "SetSpeed", "WindChanged", S_SPEED, 0 },
	{ "TakeDamage", "Damaged", S_DAMAGED, 0 },
	{ "BeginTransport", "StartTransport", S_HEIGHT, 0 }, { "EndTransport", "StopTransport", S_PLAIN, 0 },
	{ "TransportPickup", "Pickup", S_PICKUP, 0 }, { "TransportDrop", "Drop", S_DROP, 0 },
	{ "Killed", "Killed", S_KILLED, 0 } };

/* And what it asks. */
enum { Q_FROM, Q_AIMFROM, Q_SWEET, Q_KILLED, Q_NANO, Q_YARD, Q_CARRY, Q_PADS };
static const struct Queried { const char *cob, *lua; int how, weapon; } QUERIED[] = {
	{ "QueryPrimary", "FireFrom", Q_FROM, 1 }, { "QuerySecondary", "FireFrom", Q_FROM, 2 }, { "QueryTertiary", "FireFrom", Q_FROM, 3 },
	{ "AimFromPrimary", "AimFrom", Q_AIMFROM, 1 }, { "AimFromSecondary", "AimFrom", Q_AIMFROM, 2 }, { "AimFromTertiary", "AimFrom", Q_AIMFROM, 3 },
	{ "SweetSpot", "SweetSpot", Q_SWEET, 0 }, { "Killed", "Killed", Q_KILLED, 0 },
	{ "QueryNanoPiece", "NanoFrom", Q_NANO, 0 }, { "QueryBuildInfo", "QueryBuildInfo", Q_YARD, 0 },
	{ "QueryTransport", "QueryTransport", Q_CARRY, 0 }, { "QueryLandingPad", "QueryLandingPad", Q_PADS, 0 } };

/* The engine's names for a weapon past the third: AimWeapon4, FireWeapon4, QueryWeapon4 and
   AimFromWeapon4, up to 16 (the game's ExtraWeapons). The weapon's number; 0 for another name. */
static int WeaponNamed(const char *name, const char *word)
{
	const size_t n = strlen(word);
	int w;
	if (_strnicmp(name, word, n) || name[n] < '1' || name[n] > '9') return 0;
	w = name[n] - '0';
	if (name[n + 1])
	{
		if (name[n + 1] < '0' || name[n + 1] > '9' || name[n + 2]) return 0;
		w = w * 10 + name[n + 1] - '0';
	}
	return w > 3 && w <= UG_WEAPONS ? w : 0;
}

typedef struct Asked
{
	UgUnit *u;
	const char *name;
	int argc, now, result;
	const int *args;
	unsigned callback;
	int *io;
} Asked;

static double Direction(double y, double x) { return atan2(y, x) * (180.0 / 3.14159265358979323846); }

/* The function for the engine's name and its arguments, pushed; how many arguments, or -1 for none. */
static int PushStarted(lua_State *L, UgUnit *u, const struct Started *s, const int *a)
{
	const Kind *k = u->kind;
	switch (s->how)
	{
	case S_AIM:
		if (PushCallback(L, k, s->lua)) { PushSelf(L, u); PushWeapon(L, u, s->weapon); }
		else if (PushCallback(L, k, s->cob)) PushSelf(L, u);
		else return -1;
		lua_pushnumber(L, Degrees(a[0]));
		lua_pushnumber(L, Degrees(a[1]));
		return lua_gettop(L) - 1;
	case S_FIRE:
		u->shots[s->weapon - 1]++;
		if (PushCallback(L, k, s->lua)) { PushSelf(L, u); PushWeapon(L, u, s->weapon); return 2; }
		if (PushCallback(L, k, s->cob)) { PushSelf(L, u); return 1; }
		return -1;
	case S_CLEARED:
	{
		const int slot = a[0] >= 0 && a[0] < UG_WEAPONS ? a[0] + 1 : 1;
		if (PushCallback(L, k, s->lua)) { PushSelf(L, u); PushWeapon(L, u, slot); return 2; }
		if (!PushCallback(L, k, s->cob)) return -1;
		PushSelf(L, u);
		lua_pushinteger(L, a[0]);
		return 2;
	}
	case S_HIT:                                 /* a shot of its own rocks it from the other side */
		if (!PushCallback(L, k, s->lua))
		{   /* COB's RockUnit(x, z) */
			if (!PushCallback(L, k, s->cob)) return -1;
			PushSelf(L, u);
			lua_pushnumber(L, Degrees(a[0]));
			lua_pushnumber(L, Degrees(a[1]));
			return 3;
		}
		PushSelf(L, u);
		lua_pushnumber(L, Direction(s->weapon * (double)a[1], s->weapon * (double)a[0]));
		lua_pushnumber(L, Degrees(a[0]));           /* and the two tilts COB's script gets, about x and z */
		lua_pushnumber(L, Degrees(a[1]));
		return 4;
	case S_RELOAD:                              /* for a port alone: self.longestReload is a field */
		if (!PushCallback(L, k, s->cob)) return -1;
		PushSelf(L, u);
		lua_pushinteger(L, a[0]);
		return 2;
	case S_RATE:
		if (PushCallback(L, k, s->lua)) { PushSelf(L, u); lua_pushinteger(L, s->weapon); return 2; }
		if (PushCallback(L, k, s->cob)) { PushSelf(L, u); return 1; }
		return -1;
	case S_WATER:
		if (!PushCallback(L, k, s->lua) && !PushCallback(L, k, s->cob)) return -1;
		PushSelf(L, u);
		lua_pushinteger(L, a[0]);
		return 2;
	case S_BUILD:
		if (!PushCallback(L, k, s->lua)) return -1;
		PushSelf(L, u);
		lua_pushnumber(L, Degrees(a[0]));
		lua_pushnumber(L, Degrees(a[1]));
		return 3;
	case S_WINDDIR:                             /* the heading comes first, and the speed with it (0x437910) */
		u->windy = 1;
		u->wind = a[0];
		if (PushCallback(L, k, s->lua)) { lua_pop(L, 1); return -2; }   /* kept for WindChanged, which the speed calls */
		if (!PushCallback(L, k, s->cob)) return -1;
		PushSelf(L, u);
		lua_pushinteger(L, a[0]);
		return 2;
	case S_SPEED:
		if (PushCallback(L, k, u->windy ? s->lua : "MetalChanged"))
		{
			PushSelf(L, u);
			lua_pushnumber(L, u->windy ? a[0] / 16.0 : a[0]);   /* the engine gives SetSpeed the wind's speed << 4 (0x437973) */
			if (!u->windy) return 2;
			lua_pushnumber(L, Degrees(u->wind));
			return 3;
		}
		if (!PushCallback(L, k, s->cob)) return -1;
		PushSelf(L, u);
		lua_pushinteger(L, a[0]);
		return 2;
	case S_DAMAGED:
		if (PushCallback(L, k, s->lua))
		{   /* the health that is left, in points as self.health; COB's word is its part in a hundred */
			PushSelf(L, u);
			if (!PushField(L, u, u->id, FD_HEALTH)) lua_pushnumber(L, 0);
			return 2;
		}
		if (PushCallback(L, k, s->cob)) { PushSelf(L, u); lua_pushinteger(L, a[0]); return 2; }
		return -1;
	case S_HEIGHT:
		if (!PushCallback(L, k, s->lua) && !PushCallback(L, k, s->cob)) return -1;
		PushSelf(L, u);
		lua_pushnumber(L, a[0] / LINEAR);
		return 2;
	case S_PICKUP: case S_DROP:                 /* a unit to take is offered; one to set down is carried already */
		if (s->how == S_PICKUP) Offer(u, a[0]);
		if (!PushCallback(L, k, s->lua) && !PushCallback(L, k, s->cob)) return -1;
		PushSelf(L, u);
		PushUnit(L, u, a[0]);
		if (s->how == S_PICKUP) return 2;
		lua_pushinteger(L, (int)((unsigned)a[1] >> 16));    /* where the order says to set it down: x, z (0x40698C..0x4069A3) */
		lua_pushinteger(L, a[1] & 0xFFFF);
		return 4;
	case S_KILLED:                              /* a death the engine does not ask the wreck of */
		if (!PushCallback(L, k, s->lua)) return -1;
		PushSelf(L, u);
		lua_pushinteger(L, a[0]);
		return 2;
	default:
		if (!PushCallback(L, k, s->lua) && !PushCallback(L, k, s->cob)) return -1;
		PushSelf(L, u);
		return 1;
	}
}

static void Slice(UgUnit *u);

/* self.weapons has an entry for each weapon the unit file gives the unit, as far as its last, whether
   the script describes it or not. */
static void ArmSelf(lua_State *L, UgUnit *u)
{
	int slot, last = 0, armed;
	for (slot = 1; slot <= UG_WEAPONS; slot++)
	{
		GAME(armed = G->armed(u->unit, slot));
		if (armed) last = slot;
	}
	for (slot = 1; slot <= last; slot++)
	{
		PushWeapon(L, u, slot);
		lua_pop(L, 1);
	}
}

static int ArmBody(lua_State *L)
{
	ArmSelf(L, (UgUnit *)lua_touserdata(L, 1));
	return 0;
}

static int CallBody(lua_State *L)
{
	Asked *q = (Asked *)lua_touserdata(L, 1);
	UgUnit *u = q->u;
	int args[4] = { 0, 0, 0, 0 }, i, nargs;
	const struct Started *s = NULL;
	struct Started past;
	Thread *t;
	lua_settop(L, 0);
	for (i = 0; i < (int)(sizeof STARTED / sizeof STARTED[0]) && !s; i++)
		if (!_stricmp(q->name, STARTED[i].cob)) s = &STARTED[i];
	if (!s)
	{
		past.cob = q->name;
		if ((past.weapon = WeaponNamed(q->name, "AimWeapon")) != 0) { past.lua = "Aim"; past.how = S_AIM; s = &past; }
		else if ((past.weapon = WeaponNamed(q->name, "FireWeapon")) != 0) { past.lua = "Fire"; past.how = S_FIRE; s = &past; }
	}
	if (!s) return 0;
	for (i = 0; i < 4 && i < q->argc; i++) args[i] = q->args[i];
	if (s->how == S_DROP && q->args) args[1] = q->args[1];     /* a word the engine writes and does not count */
	nargs = PushStarted(L, u, s, args);
	if (nargs == -2) q->result = 1;             /* taken, with nothing to run */
	if (nargs < 0) return 0;
	t = NewThread(L, u, nargs);
	if (!t)
	{
		Report(u->kind, "a unit can have 64 threads: a call of the game was not started");
		return 0;
	}
	lua_pop(L, 1);
	t->callback = q->callback;
	q->result = 1;
	if (q->now) Slice(u);                       /* as the engine's start does: a turn with no time in it (0x4B0B86) */
	return 0;
}

int UG UgHostCall(UgUnit *u, const char *name, int argc, const int *args, unsigned callback, int now)
{
	Asked q;
	if (!Runs(u)) return 0;
	q.u = u; q.name = name; q.argc = args ? argc : 0; q.args = args; q.callback = callback; q.now = now; q.result = 0; q.io = NULL;
	Enter(u, CallBody, &q);
	Left(u);
	return q.result;
}

/* script[name], a piece or a list of pieces: the answer of a question that never changes. Of a list
   the pieces take turns. */
static int PushValueOf(lua_State *L, const Kind *k, const char *name)
{
	lua_rawgeti(L, LUA_REGISTRYINDEX, k->script);
	lua_pushstring(L, name);
	lua_rawget(L, -2);
	lua_remove(L, -2);
	if (IsPiece(L, -1) || lua_istable(L, -1)) return 1;
	lua_pop(L, 1);
	return 0;
}

/* The answer on top, when it is a list, is the one of its pieces whose turn it is. */
static void TakeTurn(lua_State *L, int turn)
{
	const int n = lua_istable(L, -1) ? (int)lua_objlen(L, -1) : 0;
	if (!n) return;
	lua_rawgeti(L, -1, turn % n + 1);
	lua_remove(L, -2);
}

/* The unit's pads for aircraft, up to four: where there are more, the free ones first. */
static int Pads4(const UgUnit *u, int io[4])
{
	const Kind *k = u->kind;
	int i, all = 0, n = 0, taken, is = 0, kept;
	for (i = 0; i < k->hardCount; i++) all += k->hard[i].holds == UG_HOLDS_AIRCRAFT;
	if (!all) return 0;
	io[0] = io[1] = io[2] = io[3] = -1;
	for (taken = 0; taken < 2; taken++)
		for (i = 0; i < k->hardCount && n < 4; i++)
		{
			if (k->hard[i].holds != UG_HOLDS_AIRCRAFT) continue;
			GAME(kept = G->reserved(u->unit, k->hard[i].piece));     /* for a drone on its way there */
			if (kept) continue;
			if (all > 4) GAME(is = !PieceIsFree(u, k->hard[i].piece));
			if (is == taken) io[n++] = k->hard[i].piece;
		}
	return 1;
}

/* script:ChooseHardpoint(name [, unit]): a hardpoint's piece. carried: a seat for that unit; 0: a
   place to build a unit of the type. -1: none now, or an answer that is no such place, which is said. */
static int ChooseHard(lua_State *L, UgUnit *u, const char *name, int carried)
{
	const Kind *k = u->kind;
	const Hardpoint *h;
	int at;
	if (!PushCallback(L, k, "ChooseHardpoint")) return -1;
	PushSelf(L, u);
	lua_pushstring(L, name);
	if (carried) PushUnit(L, u, carried);
	if (!CallNow(L, u, u->kind, carried ? 3 : 2, 1) || u->gone) return -1;
	if (lua_isnil(L, -1) || (lua_isboolean(L, -1) && !lua_toboolean(L, -1))) return -1;
	at = HardGiven(L, lua_gettop(L), k);
	h = at >= 0 ? &k->hard[at] : NULL;
	if (h && Takes(h, name) && (carried ? h->holds == UG_HOLDS_PASSENGER : BuiltOn(h))) return h->piece;
	Report(u->kind, carried ? "ChooseHardpoint gives a hardpoint that holds passengers and takes the unit, or nothing"
	                        : "ChooseHardpoint gives the name of a hardpoint that takes the unit, or nothing; the build waits");
	return -1;
}

/* A piece the script gave, for this unit; -1 if it is none, which is said with what is done then. */
static int PieceGiven(lua_State *L, const UgUnit *u, const char *from, const char *then)
{
	char why[96];
	int piece;
	if (u->gone) return -1;
	piece = OwnPiece(L, -1, u->kind);
	if (piece >= 0 && G->hasPiece(u->unit, piece)) return piece;
	_snprintf(why, sizeof why - 1, "%s must give a piece of this unit; %s", from, then);
	why[sizeof why - 1] = 0;
	Report(u->kind, why);
	return -1;
}

static int QueryBody(lua_State *L)
{
	Asked *q = (Asked *)lua_touserdata(L, 1);
	UgUnit *u = q->u;
	const Kind *k = u->kind;
	const struct Queried *s = NULL;
	struct Queried past;
	int i, piece, other = 0, base, turn = 0;
	lua_settop(L, 0);
	for (i = 0; i < (int)(sizeof QUERIED / sizeof QUERIED[0]) && !s; i++)
		if (!_stricmp(q->name, QUERIED[i].cob)) s = &QUERIED[i];
	if (!s)
	{
		past.cob = q->name;
		if ((past.weapon = WeaponNamed(q->name, "QueryWeapon")) != 0) { past.lua = "FireFrom"; past.how = Q_FROM; s = &past; }
		else if ((past.weapon = WeaponNamed(q->name, "AimFromWeapon")) != 0) { past.lua = "AimFrom"; past.how = Q_AIMFROM; s = &past; }
	}
	if (!s) return 0;
	switch (s->how)
	{
	case Q_FROM: case Q_AIMFROM:
		GAME(i = G->armed(u->unit, s->weapon)); /* the engine asks for every slot, a weapon in it or not (0x43E227..) */
		if (!i) return 0;
		q->io[0] = 0;                           /* the safe answer: the model's first piece */
		turn = u->shots[s->weapon - 1];
		/* fall through */
	case Q_SWEET: case Q_NANO:
		if (s->how == Q_NANO) turn = u->sprays;
		if (PushCallback(L, k, s->lua))
		{
			PushSelf(L, u);
			if (s->weapon) PushWeapon(L, u, s->weapon);
			q->result = 1;
			q->io[0] = 0;
			if (!CallNow(L, u, u->kind, s->weapon ? 2 : 1, 1)) return 0;
		}
		else if (!PushValueOf(L, k, s->lua))
		{
			if (!PushCallback(L, k, s->cob)) return 0;
			PushSelf(L, u);
			q->result = 1;
			q->io[0] = 0;
			if (!CallNow(L, u, u->kind, 1, 1)) return 0;
		}
		q->result = 1;
		if (s->how == Q_NANO) u->sprays++;
		TakeTurn(L, turn);
		q->io[0] = 0;
		piece = PieceGiven(L, u, s->lua, "the model's first is used");
		if (piece >= 0) q->io[0] = piece;
		return 0;
	case Q_YARD: case Q_CARRY:                  /* the answer the engine set first stays for a script without it */
		if (s->how == Q_CARRY)
		{
			GAME(other = G->about(u->unit));
			Offer(u, other);
		}
		if (PushCallback(L, k, s->cob))
		{
			PushSelf(L, u);
			if (other > 0) PushUnit(L, u, other);
			else lua_pushnil(L);
			q->result = 1;
			q->io[0] = 0;
			if (!CallNow(L, u, u->kind, 2, 1)) return 0;
			piece = PieceGiven(L, u, s->cob, "the model's first is used");
			if (piece >= 0) q->io[0] = piece;
			return 0;
		}
		piece = -1;
		if (s->how == Q_YARD)
		{
			for (i = 0; i < k->hardCount && piece < 0; i++)
				if (k->hard[i].holds == UG_HOLDS_BUILD) piece = k->hard[i].piece;
		}
		else if (other > 0)
		{
			char name[32];
			TypeName(u, other, name);
			piece = (k->asks & UG_ASKS_PLACE) ? ChooseHard(L, u, name, other) : FreeSeat(u, name);
		}
		if (piece < 0) return 0;
		q->result = 1;
		q->io[0] = piece;
		return 0;
	case Q_PADS:                                /* up to four pieces: a list, or COB's four answers */
		if (!PushCallback(L, k, s->cob)) { q->result = Pads4(u, q->io); return 0; }
		PushSelf(L, u);
		q->result = 1;
		q->io[0] = q->io[1] = q->io[2] = q->io[3] = -1;     /* no pad: an aircraft is not let down on a wrong piece */
		if (!CallNow(L, u, u->kind, 1, 4)) return 0;
		base = lua_gettop(L) - 3;
		if (lua_istable(L, base))
		{
			lua_settop(L, base);
			for (i = 1; i <= 4; i++) lua_rawgeti(L, base, i);
			lua_remove(L, base);
		}
		for (i = 0; i < 4; i++)
		{
			if (lua_isnil(L, base + i)) continue;
			lua_pushvalue(L, base + i);
			piece = PieceGiven(L, u, s->cob, "that pad is left out");
			lua_pop(L, 1);
			if (piece >= 0) q->io[i] = piece;
		}
		return 0;
	default:                                    /* Killed: io[0] the severity, io[1] the wreck */
		q->result = 1;
		q->io[1] = 1;
		if (!PushCallback(L, k, s->lua)) return 0;
		PushSelf(L, u);
		lua_pushinteger(L, q->io[0]);
		if (!CallNow(L, u, u->kind, 2, 1)) return 0;
		if (lua_type(L, -1) == LUA_TNUMBER && lua_tonumber(L, -1) >= 1 && lua_tonumber(L, -1) <= 3) q->io[1] = (int)lua_tonumber(L, -1);
		else if (lua_type(L, -1) == LUA_TSTRING && !strcmp(lua_tostring(L, -1), "none")) q->io[1] = 0;
		else if (!lua_isnil(L, -1)) Report(u->kind, "Killed gives the wreck: 1, 2, 3 or \"none\"; the first is left");
		return 0;
	}
}

int UG UgHostQuery(UgUnit *u, const char *name, int io[4])
{
	Asked q;
	int kept[4];
	if (!Runs(u)) return 0;
	memcpy(kept, io, sizeof kept);
	q.u = u; q.name = name; q.argc = 0; q.args = NULL; q.callback = 0; q.now = 1; q.result = 0; q.io = io;
	Enter(u, QueryBody, &q);
	Left(u);
	if (!q.result) memcpy(io, kept, sizeof kept);
	return q.result;
}

/* ---- what the game asks about a weapon, on the machine that decides for the unit ---- */

typedef struct WeaponAsked { UgUnit *u; int slot, result, count; const int *ids; } WeaponAsked;

static int CanFireBody(lua_State *L)
{
	WeaponAsked *q = (WeaponAsked *)lua_touserdata(L, 1);
	UgUnit *u = q->u;
	lua_settop(L, 0);
	if (!PushCallback(L, u->kind, "CanFire")) return 0;
	PushSelf(L, u);
	PushWeapon(L, u, q->slot);
	if (!CallNow(L, u, u->kind, 2, 1)) return 0;
	if (lua_isboolean(L, -1) && !lua_toboolean(L, -1)) q->result = 0;       /* false and nothing else holds the shot */
	return 0;
}

static int ChooseBody(lua_State *L)
{
	WeaponAsked *q = (WeaponAsked *)lua_touserdata(L, 1);
	UgUnit *u = q->u;
	int i, answer;
	lua_settop(L, 0);
	if (!PushCallback(L, u->kind, "ChooseTarget")) return 0;
	PushSelf(L, u);
	PushWeapon(L, u, q->slot);
	PushUnits(L, u, q->ids, q->count);
	if (!CallNow(L, u, u->kind, 3, 1)) return 0;
	answer = lua_gettop(L);
	if (lua_isnil(L, answer) || (lua_isboolean(L, answer) && !lua_toboolean(L, answer))) { q->result = 0; return 0; }
	if (UnitGiven(L, answer, u))
	{
		const int id = UnitGiven(L, answer, u);
		for (i = 0; i < q->count; i++)
			if (q->ids[i] == id) q->result = id;
	}
	if (q->result < 0) Report(u->kind, "ChooseTarget gives one of the targets it was given, or nothing; the game's own choice is taken");
	return 0;
}

static int AskWeapon(UgUnit *u, int slot, int what, lua_CFunction body, WeaponAsked *q)
{
	if (!(UgHostAsks(u) & what) || slot < 1 || slot > UG_WEAPONS) return 0;
	q->u = u;
	q->slot = slot;
	Enter(u, body, q);
	Left(u);
	return 1;
}

typedef struct CallAsked { UgUnit *u; int other, yes; } CallAsked;

static int CallInBody(lua_State *L)
{
	CallAsked *q = (CallAsked *)lua_touserdata(L, 1);
	UgUnit *u = q->u;
	lua_settop(L, 0);
	if (!PushCallback(L, u->kind, "CanCallIn")) return 0;
	PushSelf(L, u);
	PushUnit(L, u, q->other);
	if (!CallNow(L, u, u->kind, 2, 1)) return 0;
	q->yes = lua_toboolean(L, -1);
	return 0;
}

int UG UgHostCallIn(UgUnit *u, int other)
{
	CallAsked q;
	if (!(UgHostAsks(u) & UG_ASKS_CALLIN) || other <= 0) return 0;
	q.u = u; q.other = other; q.yes = 0;
	Enter(u, CallInBody, &q);
	Left(u);
	return q.yes;
}

static int PieceOfKind(const Kind *k, const char *name)
{
	int i;
	if (!name || !k->pieceNames) return -1;
	for (i = 0; i < k->pieceCount; i++)
		if (!_stricmp(k->pieceNames[i], name)) return i;
	return -1;
}

int UG UgHostTypePiece(const char *type, const char *name)
{
	int k, i;
	for (k = 0; type && s_L && k < s_kindCount; k++)
		if (s_kinds[k] && s_kinds[k]->state == K_RUNS && !_stricmp(s_kinds[k]->name, type)) return PieceOfKind(s_kinds[k], name);
	for (k = 0; type && s_L && k < s_kindCount; k++)        /* a form runs the script that names it */
		for (i = 0; s_kinds[k] && s_kinds[k]->state == K_RUNS && i < s_kinds[k]->formCount; i++)
			if (s_kinds[k]->forms[i].runs && !_stricmp(s_kinds[k]->forms[i].unit, type)) return PieceOfKind(s_kinds[k], name);
	return -2;
}

const char *UG UgHostPieceName(const UgUnit *u, int piece)
{
	return u && u->kind->pieceNames && piece >= 0 && piece < u->kind->pieceCount ? u->kind->pieceNames[piece] : NULL;
}

typedef struct SteerAsked { UgUnit *u; const UgGoal *goal; double heading, speed; int has; } SteerAsked;

static int SteerBody(lua_State *L)
{
	SteerAsked *q = (SteerAsked *)lua_touserdata(L, 1);
	UgUnit *u = q->u;
	int i;
	lua_settop(L, 0);
	if (!PushCallback(L, u->kind, "Steer")) return 0;
	PushSelf(L, u);
	lua_createtable(L, 0, 5);
	lua_pushnumber(L, q->goal->x); lua_setfield(L, -2, "x");
	lua_pushnumber(L, q->goal->z); lua_setfield(L, -2, "z");
	lua_pushboolean(L, q->goal->last); lua_setfield(L, -2, "last");
	lua_pushnumber(L, q->goal->heading); lua_setfield(L, -2, "heading");
	lua_pushnumber(L, q->goal->speed); lua_setfield(L, -2, "speed");
	if (!CallNow(L, u, u->kind, 2, 2)) return 0;
	for (i = 0; i < 2; i++)
	{   /* the heading, then the speed: a number, or nothing for the game's own */
		const int at = i - 2;
		double v;
		if (lua_isnil(L, at)) continue;
		v = lua_type(L, at) == LUA_TNUMBER ? lua_tonumber(L, at) : -1e300;
		if (!(v > -1e6 && v < 1e6) || (i == 1 && v < 0))
		{   /* said once for the two: the game's own for both */
			Report(u->kind, "Steer gives a heading in degrees and a speed in map pixels a second, or nothing for the game's own");
			q->has = 0;
			break;
		}
		if (i == 0) { q->heading = v; q->has |= UG_STEERS_HEADING; }
		else { q->speed = v; q->has |= UG_STEERS_SPEED; }
	}
	return 0;
}

int UG UgHostSteer(UgUnit *u, const UgGoal *goal, double *heading, double *speed)
{
	SteerAsked q;
	if (!(UgHostAsks(u) & UG_ASKS_STEER) || !goal) return 0;
	q.u = u; q.goal = goal; q.heading = q.speed = 0; q.has = 0;
	Enter(u, SteerBody, &q);
	Left(u);
	if ((q.has & UG_STEERS_HEADING) && heading) *heading = q.heading;
	if ((q.has & UG_STEERS_SPEED) && speed) *speed = q.speed;
	return q.has;
}

/* script:OrderChanged(order): the unit's order is another than a tick ago, or it has none now. */
static int OrderBody(lua_State *L)
{
	UgUnit *u = (UgUnit *)lua_touserdata(L, 1);
	lua_settop(L, 0);
	if (!PushCallback(L, u->kind, "OrderChanged")) return 0;
	PushSelf(L, u);
	if (u->hasOrder) PushOrder(L, u, &u->order);
	else lua_pushnil(L);
	if (NewThread(L, u, 2)) Slice(u);
	return 0;
}

static void Orders(UgUnit *u)
{
	UgOrder o;
	int has;
	memset(&o, 0, sizeof o);
	has = G->order(u->unit, &o) != 0;
	o.kind[sizeof o.kind - 1] = 0;
	if (u->orderSeen && has == u->hasOrder
	    && (!has || (!strcmp(o.kind, u->order.kind) && o.unit == u->order.unit && o.x == u->order.x && o.z == u->order.z)))
		return;
	u->order = o;
	u->hasOrder = has;
	if (!u->orderSeen) { u->orderSeen = 1; return; }
	Enter(u, OrderBody, u);
}

int UG UgHostAsks(const UgUnit *u) { return Runs(u) ? u->kind->asks & ASKS_GAME : 0; }

int UG UgHostHolds(const UgUnit *u, int piece)
{
	const int h = u && s_L && !u->gone ? HardAt(u->kind, piece) : -1;
	return h >= 0 ? u->kind->hard[h].holds : UG_HOLDS_NOTHING;
}

static int HardCount(const UgUnit *u) { return Runs(u) ? u->kind->hardCount : 0; }

int UG UgHostTargetable(const UgUnit *u, int piece, int on)
{
	const int h = HardCount(u) ? HardAt(u->kind, piece) : -1;
	int i;
	if (h < 0) return 0;
	for (i = 0; i < u->saidCount; i++)
		if (u->said[i].id == on && u->said[i].targetable >= 0) return u->said[i].targetable;
	return u->kind->hard[h].targetable;
}

int UG UgHostFights(const UgUnit *u, int piece)
{
	const int h = HardCount(u) ? HardAt(u->kind, piece) : -1;
	return h >= 0 && u->kind->hard[h].fights;
}

int UG UgHostHardpointPiece(const UgUnit *u, int h) { return h >= 0 && h < HardCount(u) ? u->kind->hard[h].piece : -1; }

int UG UgHostTakes(const UgUnit *u, const char *name)
{
	int h;
	for (h = 0; name && h < HardCount(u); h++)
		if (BuiltOn(&u->kind->hard[h]) && Takes(&u->kind->hard[h], name)) return 1;
	return 0;
}

typedef struct HardAsked { UgUnit *u; const char *name; int piece; } HardAsked;

static int HardBody(lua_State *L)
{
	HardAsked *q = (HardAsked *)lua_touserdata(L, 1);
	lua_settop(L, 0);
	q->piece = ChooseHard(L, q->u, q->name, 0);
	return 0;
}

int UG UgHostHardpoint(UgUnit *u, const char *name)
{
	HardAsked q;
	int h;
	if (!HardCount(u) || !name) return -1;
	if (!(u->kind->asks & UG_ASKS_PLACE))
	{   /* the first free one that takes it */
		for (h = 0; h < u->kind->hardCount; h++)
			if (BuiltOn(&u->kind->hard[h]) && Takes(&u->kind->hard[h], name) && PieceIsFree(u, u->kind->hard[h].piece))
				return u->kind->hard[h].piece;
		return -1;
	}
	q.u = u; q.name = name; q.piece = -1;
	Enter(u, HardBody, &q);
	Left(u);
	return q.piece;
}

int UG UgHostCanFire(UgUnit *u, int slot)
{
	WeaponAsked q = { NULL, 0, 1, 0, NULL };
	AskWeapon(u, slot, UG_ASKS_FIRE, CanFireBody, &q);
	return q.result;
}

int UG UgHostChoose(UgUnit *u, int slot, const int *ids, int count)
{
	WeaponAsked q = { NULL, 0, -1, 0, NULL };
	if (count < 1) return -1;
	q.ids = ids;
	q.count = count > UG_TARGETS ? UG_TARGETS : count;
	AskWeapon(u, slot, UG_ASKS_TARGET, ChooseBody, &q);
	return q.result;
}

static int Due(const UgUnit *u, const Thread *t)
{
	switch (t->state)
	{
	case T_READY: return 1;
	case T_SLEEP: return u->ticks >= t->wake;
	case T_TURN: return !Busy(u, t->piece, t->axis, 1);
	case T_MOVE: return !Busy(u, t->piece, t->axis, 0);
	case T_CALL: return u->threads[t->callee].state == T_FREE || u->threads[t->callee].serial != t->calleeSerial;
	default: return 0;
	}
}

/* One pass over the unit's threads in the order of their slots, each that is due run once: COB's
   own turn (0x4B0D7F). A thread takes the lowest free slot, as COB's does (0x4B08C0), so one started
   in the pass runs in it when its slot comes after its starter's, and at the next tick otherwise. */
static void Slice(UgUnit *u)
{
	int i;
	for (i = 0; i < u->threadTop && !u->gone; i++)      /* the top moves with a thread started in the pass */
		if (u->threads[i].state != T_FREE && Due(u, &u->threads[i])) Resume(u, &u->threads[i]);
}

static int TickBody(lua_State *L)
{
	UgUnit *u = (UgUnit *)lua_touserdata(L, 1);
	lua_settop(L, 0);
	Slice(u);
	if (!u->gone && u->tweenCount) StepTweens(L, u);
	return 0;
}

static int LoadedBody(lua_State *L);

/* News of a unit on this one's pieces, or of its drone: script[name](self, unit, hardpoint), started
   as a call of the game is. type: the unit has left the game, and this was its type. */
typedef struct UnitEvent { UgUnit *u; const char *name, *type; int id, piece; double progress; } UnitEvent;

/* The name of the hardpoint, or else of the piece; nil for none. */
static void PushPlaceName(lua_State *L, const Kind *k, int piece)
{
	const int h = HardAt(k, piece);
	if (h >= 0) lua_pushstring(L, k->hard[h].name);
	else if (piece >= 0 && piece < k->pieceCount) lua_pushstring(L, k->pieceNames[piece]);
	else lua_pushnil(L);
}

static int UnitBody(lua_State *L)
{
	const UnitEvent *e = (const UnitEvent *)lua_touserdata(L, 1);
	UgUnit *u = e->u;
	lua_settop(L, 0);
	if (!PushCallback(L, u->kind, e->name)) return 0;
	PushSelf(L, u);
	if (e->type) PushGone(L, e->id, e->type, e->progress);
	else PushUnit(L, u, e->id);
	PushPlaceName(L, u->kind, e->piece);
	if (NewThread(L, u, 3)) Slice(u);
	return 0;
}

static void UnitEvents(UgUnit *u, const char *name, int id, int piece, const char *type, double progress)
{
	UnitEvent e;
	char kept[32];                              /* the caller's may go with the unit */
	Copy(kept, sizeof kept, type);
	e.u = u; e.name = name; e.id = id; e.piece = piece; e.type = type ? kept : NULL; e.progress = progress;
	Enter(u, UnitBody, &e);
}

/* What the unit had on it is on another now: the unit became that one. Its script is told of no loss,
   also where the engine's own message of that comes before the script's, on the machines that do not
   decide for the unit. */
static int Elsewhere(const UgUnit *u, int other)
{
	const int with = G->carrier(other);
	return with && with != u->id;
}

static int IsGone(int id) { return G->playerOf(id) < 0; }

/* The units on this one, against those of its last tick: the engine sets one down on a pad and takes
   it off again with no call to the unit's script (0x4118E0), so the script is told here. What was
   begun there and let go is Builds' to tell of, and an extension Extensions'. */
static void Pads(UgUnit *u)
{
	int now[MAX_CARRIED], count, i, j;
	count = G->carried(u->unit, now, MAX_CARRIED);
	if (count > MAX_CARRIED) count = MAX_CARRIED;
	if (!count && !u->landedCount) return;
	if (!u->landed) u->landed = (Landed *)calloc(MAX_CARRIED, sizeof *u->landed);
	if (!u->landed) return;
	for (i = 0; i < u->landedCount && !u->gone; )
	{
		int piece = -1, flies = 0;
		for (j = 0; j < count && now[j] != u->landed[i].id; j++) {}
		if (j < count)
		{
			if (G->aboard(u->id, now[j], &piece, &flies)) u->landed[i].piece = piece;
			if (!u->landed[i].name[0]) TypeName(u, now[j], u->landed[i].name);
			i++;
			continue;
		}
		{
			const Landed was = u->landed[i];
			const int holds = UgHostHolds(u, was.piece), gone = IsGone(was.id);
			u->landed[i] = u->landed[--u->landedCount];
			if (Elsewhere(u, was.id) || (was.made && holds != UG_HOLDS_DRONE)) continue;
			if (!gone) UnitEvents(u, "UnitLeft", was.id, was.piece, NULL, 0);
			else if (G->motherOf(was.id) != u->id) UnitEvents(u, "UnitLost", was.id, was.piece, was.name, 1);      /* the game tells of its drones (UgHostDrone) */
		}
	}
	for (j = 0; j < count && !u->gone && u->landedCount < MAX_CARRIED; j++)
	{
		int piece = -1, flies = 0;
		Landed *l;
		for (i = 0; i < u->landedCount && u->landed[i].id != now[j]; i++) {}
		if (i < u->landedCount || !G->aboard(u->id, now[j], &piece, &flies)) continue;
		if (UgHostHolds(u, piece) == UG_HOLDS_EXTENSION) continue;
		l = &u->landed[u->landedCount++];
		l->id = now[j];
		l->piece = piece;
		l->made = !G->built(now[j]);
		TypeName(u, now[j], l->name);
		if (!l->made) UnitEvents(u, "UnitArrived", now[j], piece, NULL, 0);
	}
}

void UG UgHostDrone(UgUnit *u, int what, int drone, int piece, const char *name)
{
	static const char *const NAMES[] = { "UnitIdle", "UnitLost", "UnitRepaired" };
	if (!Runs(u) || what < UG_DRONE_IDLE || what > UG_DRONE_REPAIRED) return;
	UnitEvents(u, NAMES[what], drone, piece, what == UG_DRONE_LOST ? (name ? name : "") : NULL, 1);
	Left(u);
}

/* The hardpoint whose settings a drone of the type is under: the first that takes it (they agree: ReadHardpoints). */
static const Hardpoint *DockOf(const UgUnit *u, const char *name)
{
	int h;
	for (h = 0; u && name && h < u->kind->hardCount; h++)
		if (u->kind->hard[h].holds == UG_HOLDS_DRONE && Takes(&u->kind->hard[h], name)) return &u->kind->hard[h];
	return NULL;
}

int UG UgHostDroneType(const UgUnit *u, const char *name) { return Runs(u) && DockOf(u, name) != NULL; }
int UG UgHostDroneRange(const UgUnit *u, const char *name) { const Hardpoint *h = DockOf(u, name); return h ? h->range : -1; }
int UG UgHostDronesStay(const UgUnit *u, const char *name) { const Hardpoint *h = DockOf(u, name); return h && h->stay; }
int UG UgHostRepairs(const UgUnit *u, int piece, const char *name)
{
	const int h = HardCount(u) ? HardAt(u->kind, piece) : -1;
	if (h < 0 || (name && !Takes(&u->kind->hard[h], name))) return 0;
	return (u->kind->hard[h].holds == UG_HOLDS_AIRCRAFT ? UG_REPAIRS_AIRCRAFT : 0) | (u->kind->hard[h].repairs ? UG_REPAIRS_DRONES : 0);
}

int UG UgHostMenuValue(const UgUnit *u, int i, UgMenuValue *out)
{
	if (!Runs(u) || i < 0 || i >= u->menuCount) return 0;
	*out = u->menu[i];
	return 1;
}

/* script:Message(from, name, value): the player used the unit's menu, and is who it is from. */
typedef struct MenuEvent { UgUnit *u; const UgMenuValue *v; int has; } MenuEvent;
static int MenuBody(lua_State *L)
{
	MenuEvent *e = (MenuEvent *)lua_touserdata(L, 1);
	lua_settop(L, 0);
	if (!PushCallback(L, e->u->kind, "Message")) return 0;
	e->has = 1;
	PushSelf(L, e->u);
	PushPlayer(L, G->playerOf(e->u->id) + 1);
	lua_pushstring(L, e->v->name);
	switch (e->v->is)
	{
	case UG_MENU_NUMBER: lua_pushnumber(L, e->v->number); break;
	case UG_MENU_WORD: lua_pushstring(L, e->v->text); break;
	default: lua_pushboolean(L, e->v->is == UG_MENU_TRUE); break;
	}
	if (NewThread(L, e->u, 4)) Slice(e->u);
	return 0;
}

int UG UgHostMenuPress(UgUnit *u, const UgMenuValue *pressed)
{
	MenuEvent e;
	if (!Runs(u) || !u->mine || !pressed) return 0;
	e.u = u; e.v = pressed; e.has = 0;
	Enter(u, MenuBody, &e);
	Left(u);
	return e.has;
}

/* In an extension's own script, script:Mounted(host, hardpoint), started as a call of the game is. */
typedef struct HardEvent { UgUnit *u; const char *hardpoint; int host; } HardEvent;
static int MountedBody(lua_State *L)
{
	const HardEvent *e = (const HardEvent *)lua_touserdata(L, 1);
	UgUnit *u = e->u;
	lua_settop(L, 0);
	if (!PushCallback(L, u->kind, "Mounted")) return 0;
	PushSelf(L, u);
	PushUnit(L, u, e->host);
	lua_pushstring(L, e->hardpoint);
	if (NewThread(L, u, 3)) Slice(u);
	return 0;
}

static void Unsaid(UgUnit *u, int id)
{
	int i;
	for (i = 0; i < u->saidCount; i++)
		if (u->said[i].id == id) { u->said[i] = u->said[--u->saidCount]; return; }
}

/* What is on each hardpoint, against what was at the unit's last tick: its health bar as the
   hardpoint or the script has it, and as every unit's again once it is off. Then the finished
   extension on each that holds one, the same on every machine, so the scripts are told here. */
static void Extensions(UgUnit *u)
{
	Kind *k = u->kind;
	const int quiet = u->mountedQuiet;
	char why[UG_WHY];
	int h, i;
	if (!u->mounted)
	{
		u->mounted = (Mounted *)calloc((size_t)k->hardCount, sizeof *u->mounted);
		if (!u->mounted) return;
	}
	u->mountedQuiet = 0;
	for (i = u->saidCount - 1; i >= 0; i--)
	{   /* of a unit that is no longer this one's; one just set may not be known here yet */
		const int id = u->said[i].id;
		if (quiet && u->said[i].bar >= 0) G->healthBar(id, u->said[i].bar, why);
		if (IsGone(id) || (u->ticks - u->said[i].since > 2 * SECOND && G->carrier(id) != u->id && G->motherOf(id) != u->id)) Unsaid(u, id);
	}
	for (h = 0; h < k->hardCount && !u->gone && k == u->kind && u->mounted; h++)
	{
		const int on = G->onPiece(u->unit, k->hard[h].piece, 0);
		int now;
		char hardpoint[32];
		if (on != u->hardHas[h])
		{   /* after its own Create, which may have set its bar too: the later of the two counts */
			const int was = u->hardHas[h], bar = on ? BarOf(u, h, on) : -1;
			u->hardHas[h] = on;
			if (was && !k->hard[h].bar && !IsGone(was) && G->carrier(was) != u->id && BarOf(u, h, was) == 0) G->healthBar(was, 1, why);
			if (bar >= 0) G->healthBar(on, bar, why);
		}
		if (k->hard[h].holds != UG_HOLDS_EXTENSION) continue;
		now = on && OnHardpoint(u, h) == on && G->built(on) ? on : 0;
		if (now == u->mounted[h].id) continue;
		Copy(hardpoint, sizeof hardpoint, k->hard[h].name);
		if (u->mounted[h].id)
		{
			const Mounted was = u->mounted[h];
			const int lost = !Elsewhere(u, was.id);
			u->mounted[h].id = 0;
			if (!quiet && lost) UnitEvents(u, "UnitLost", was.id, k->hard[h].piece, was.name, 1);
			if (u->gone || k != u->kind || !u->mounted) return;
		}
		if (now)
		{
			UgUnit *e;
			u->mounted[h].id = now;
			TypeName(u, now, u->mounted[h].name);
			if (quiet) continue;
			UnitEvents(u, "UnitFinished", now, k->hard[h].piece, NULL, 0);
			e = ById(now);
			if (e && !e->gone && e->kind->state == K_RUNS)
			{
				HardEvent m;
				m.u = e; m.hardpoint = hardpoint; m.host = u->id;
				Enter(e, MountedBody, &m);
				Left(e);
			}
		}
	}
}

/* The units under construction on the unit, against those of its last tick: the same on every
   machine, whoever builds them, so the script is told here. */
static void Builds(UgUnit *u)
{
	UgJob now[UG_JOBS];
	int count, i, j;
	count = G->jobs(u->unit, now, UG_JOBS);
	if (count > UG_JOBS) count = UG_JOBS;
	if (!count && !u->buildingCount) return;
	if (!u->building) u->building = (Frame *)calloc(UG_JOBS, sizeof *u->building);
	if (!u->building) return;
	for (i = 0; i < u->buildingCount && !u->gone; )
	{
		for (j = 0; j < count && (now[j].id != u->building[i].id || now[j].piece != u->building[i].piece); j++) {}
		if (j < count)
		{
			u->building[i].done = now[j].left < 0 ? 1 : now[j].left > 1 ? 0 : 1 - now[j].left;
			i++;
			continue;
		}
		{
			const Frame was = u->building[i];
			u->building[i] = u->building[--u->buildingCount];
			if (!G->built(was.id)) { if (!Elsewhere(u, was.id)) UnitEvents(u, "UnitCancelled", was.id, was.piece, was.name, was.done); }
			else if (UgHostHolds(u, was.piece) != UG_HOLDS_EXTENSION) UnitEvents(u, "UnitFinished", was.id, was.piece, NULL, 0);
		}
	}
	for (j = 0; j < count && !u->gone && u->buildingCount < UG_JOBS; j++)
	{
		Frame *f;
		for (i = 0; i < u->buildingCount && (u->building[i].id != now[j].id || u->building[i].piece != now[j].piece); i++) {}
		if (i < u->buildingCount) continue;
		f = &u->building[u->buildingCount++];
		f->id = now[j].id;
		f->piece = now[j].piece;
		f->done = 0;
		TypeName(u, now[j].id, f->name);
		UnitEvents(u, "UnitBegun", now[j].id, now[j].piece, NULL, 0);
	}
}

/* The unit's turn, as far as it stays in the game. */
static void TickUnit(UgUnit *u)
{
	int i, due;
	u->ticks++;
	u->mine = G->mine(u->unit) != 0;            /* it can change hands */
	if (u->loaded)
	{   /* out of a saved game: Loaded before the threads Create left go on, and so before any event, which gives them a turn */
		u->loaded = 0;
		if (u->kind->state == K_RUNS)
		{
			Enter(u, LoadedBody, u);
			if (u->gone) return;
		}
	}
	if ((u->kind->asks & HAS_PADS) && u->kind->state == K_RUNS)
	{
		Pads(u);
		if (u->gone) return;
	}
	if ((u->kind->asks & HAS_BAYS) && u->kind->state == K_RUNS)
	{
		Builds(u);
		if (u->gone) return;
	}
	if (u->kind->hardCount && u->kind->state == K_RUNS)
	{
		Extensions(u);
		if (u->gone) return;
	}
	if ((u->kind->asks & HAS_ORDERS) && u->mine && u->kind->state == K_RUNS)
	{
		Orders(u);
		if (u->gone) return;
	}
	due = u->tweenCount;
	for (i = 0; i < u->threadTop && !due && u->threadCount; i++)
		due = u->threads[i].state != T_FREE && Due(u, &u->threads[i]);
	if (due && u->kind->state == K_RUNS)        /* stopped: its threads and its moves in time wait for the file */
	{
		Enter(u, TickBody, u);
		if (u->gone) return;
	}
	G->step(u->unit);
}

void UG UgHostTick(UgUnit *u)
{
	if (!u || !s_L || u->gone) return;
	u->entered++;                               /* there to the end of its turn, also when it leaves the game in it */
	TickUnit(u);
	u->entered--;
	if (u->gone) { Left(u); return; }
	{   /* what the scripts cost a tick, over the last game second */
		const double now = G->gameTime();
		if (now < s_windowAt) s_windowAt = now;
		if (now - s_windowAt >= 1.0)
		{
			s_msPerTick = (s_ms - s_msWindow) / ((now - s_windowAt) * TICKS);
			s_msWindow = s_ms;
			s_windowAt = now;
		}
	}
}

/* ---------------------------------------------------------------------------------- saved games */

/* A unit's table as bytes: a mark, the table, the units on the unit (KEEP_LANDED) and what the script set for units of its pieces (KEEP_HARD). A value
   is one byte for what it is, and
     V_NUMBER  the eight bytes of the number
     V_STRING  its length in four bytes, and its bytes
     V_TABLE   the count of its pairs in four bytes, then each pair's key and value
     V_SEEN    in four bytes, which of the tables before it this is again, counted from 0 as they began
     V_PIECE   the piece's number in the model, in four bytes
     V_UNIT    the unit's number in the game, in four bytes
   Kept: true, false, numbers, strings, tables, pieces and units, under keys that are true, false,
   a number, a string or a piece. A function, a thread or anything else is left out with its key. */
enum { V_FALSE = 1, V_TRUE, V_NUMBER, V_STRING, V_TABLE, V_SEEN, V_PIECE, V_UNIT };
#define KEEP_MARK "TLS1"
enum { KEEP_LANDED = 0x4C, KEEP_HARD = 0x48 };
#define KEEP_MOST (256u * 1024u)                /* a unit's table in a saved game, in bytes */
#define KEEP_DEEP 48                            /* tables inside tables */

typedef struct Kept { unsigned char *bytes; size_t size, room; int over, deep, tables; } Kept;
static Kept s_kept;

static void KeepBytes(Kept *k, const void *from, size_t n)
{
	if (k->over) return;
	if (k->size + n > KEEP_MOST) { k->over = 1; return; }
	if (k->size + n > k->room)
	{
		const size_t room = (k->size + n) * 2;
		unsigned char *more = (unsigned char *)realloc(k->bytes, room);
		if (!more) { k->over = 1; return; }
		k->bytes = more;
		k->room = room;
	}
	memcpy(k->bytes + k->size, from, n);
	k->size += n;
}

static void KeepByte(Kept *k, int v) { const unsigned char b = (unsigned char)v; KeepBytes(k, &b, 1); }
static void KeepCount(Kept *k, unsigned v) { KeepBytes(k, &v, 4); }

/* The value on top, which stays there. 0: not one that is kept, and nothing is written. The tables
   met so far are at index 2, each under itself with its number. */
static int KeepValue(lua_State *L, Kept *k, int depth, int key)
{
	switch (lua_type(L, -1))
	{
	case LUA_TBOOLEAN:
		KeepByte(k, lua_toboolean(L, -1) ? V_TRUE : V_FALSE);
		return 1;
	case LUA_TNUMBER:
	{
		const double v = lua_tonumber(L, -1);
		KeepByte(k, V_NUMBER);
		KeepBytes(k, &v, 8);
		return 1;
	}
	case LUA_TSTRING:
	{
		size_t n;
		const char *text = lua_tolstring(L, -1, &n);
		KeepByte(k, V_STRING);
		KeepCount(k, (unsigned)n);
		KeepBytes(k, text, n);
		return 1;
	}
	case LUA_TUSERDATA:
		if (IsPiece(L, -1))
		{
			KeepByte(k, V_PIECE);
			KeepCount(k, (unsigned)((const Piece *)lua_touserdata(L, -1))->index);
			return 1;
		}
		if (!key && IsOther(L, -1))
		{
			KeepByte(k, V_UNIT);
			KeepCount(k, (unsigned)((const Other *)lua_touserdata(L, -1))->id);
			return 1;
		}
		return 0;
	case LUA_TTABLE:
	{
		size_t countAt;
		unsigned count = 0;
		if (key) return 0;
		lua_pushvalue(L, -1);
		lua_rawget(L, 2);
		if (lua_isnumber(L, -1))
		{
			KeepByte(k, V_SEEN);
			KeepCount(k, (unsigned)lua_tointeger(L, -1));
			lua_pop(L, 1);
			return 1;
		}
		lua_pop(L, 1);
		if (depth >= KEEP_DEEP) { k->deep = 1; return 0; }
		luaL_checkstack(L, 8, "a table too deep to keep");
		lua_pushvalue(L, -1);
		lua_pushinteger(L, k->tables++);
		lua_rawset(L, 2);
		KeepByte(k, V_TABLE);
		countAt = k->size;
		KeepCount(k, 0);
		lua_pushnil(L);
		while (lua_next(L, -2))
		{
			const size_t before = k->size;
			int kept;
			lua_pushvalue(L, -2);               /* the key, which lua_next needs as it is */
			kept = !(depth == 0 && lua_type(L, -1) == LUA_TSTRING && Games(lua_tostring(L, -1))) && KeepValue(L, k, depth, 1);
			lua_pop(L, 1);
			if (kept && KeepValue(L, k, depth + 1, 0)) count++;
			else if (!k->over) k->size = before;
			lua_pop(L, 1);
		}
		if (!k->over) memcpy(k->bytes + countAt, &count, 4);
		return 1;
	}
	default:
		return 0;
	}
}

static int KeepBody(lua_State *L)
{
	UgUnit *u = (UgUnit *)lua_touserdata(L, 1);
	int i;
	lua_settop(L, 1);
	lua_newtable(L);
	KeepBytes(&s_kept, KEEP_MARK, 4);
	PushSelf(L, u);
	KeepValue(L, &s_kept, 0, 0);
	/* after the table, the units on the unit that its script was told of, or not to tell of */
	KeepByte(&s_kept, KEEP_LANDED);
	KeepCount(&s_kept, (unsigned)u->landedCount);
	for (i = 0; i < u->landedCount; i++)
	{
		KeepCount(&s_kept, (unsigned)u->landed[i].id);
		KeepCount(&s_kept, (unsigned)u->landed[i].piece);
		KeepByte(&s_kept, u->landed[i].made);
	}
	KeepByte(&s_kept, KEEP_HARD);               /* and what it set for units of its pieces */
	KeepCount(&s_kept, (unsigned)u->saidCount);
	for (i = 0; i < u->saidCount; i++)
	{
		KeepCount(&s_kept, (unsigned)u->said[i].id);
		KeepByte(&s_kept, u->said[i].targetable);
		KeepByte(&s_kept, u->said[i].bar);
	}
	return 0;
}

static void KeepNothing(Kept *k) { k->size = 0; k->over = k->deep = k->tables = 0; }

const void *UG UgHostKeep(UgUnit *u, size_t *size)
{
	Kept *k = &s_kept;
	int ok;
	*size = 0;
	if (!u || !s_L || u->gone || u->self == LUA_NOREF) return NULL;
	KeepNothing(k);
	ok = Protected(KeepBody, u, u->kind);
	if (k->deep) Report(u->kind, "the unit's table has tables over 48 deep: a saved game is without those");
	if (k->over) Report(u->kind, "the unit's table is over 256 KB: a saved game is without it");
	if (!ok || k->over) return NULL;
	*size = k->size;
	return k->bytes;
}

static int KeepSharedBody(lua_State *L)
{
	const int player = *(const int *)lua_touserdata(L, 1);
	lua_settop(L, 1);
	lua_newtable(L);
	KeepBytes(&s_kept, KEEP_MARK, 4);
	lua_rawgeti(L, LUA_REGISTRYINDEX, s_shared);
	lua_rawgeti(L, -1, player + 1);
	KeepValue(L, &s_kept, 1, 0);                /* 1: no name is left out as one of a unit's own that the game sets */
	return 0;
}

const void *UG UgHostKeepShared(int player, size_t *size)
{
	*size = 0;
	if (!s_L || player < 0 || player >= LC_MAX_PLAYERS || !s_sharedCount[player]) return NULL;
	KeepNothing(&s_kept);
	if (!Protected(KeepSharedBody, &player, NULL) || s_kept.over) return NULL;
	*size = s_kept.size;
	return s_kept.bytes;
}

/* u: the unit whose table it is; NULL for a player's shared values, which hold no pieces. */
typedef struct Got { const unsigned char *at, *past, *end; unsigned tables; UgUnit *u; int player; } Got;

static int GotCount(Got *g, unsigned *v)
{
	if (g->end - g->at < 4) return 0;
	memcpy(v, g->at, 4);
	g->at += 4;
	return 1;
}

/* One value of the bytes is whole and can be made: nothing of the state is touched. */
static int GotRight(Got *g, int depth, int key)
{
	unsigned n, i;
	if (g->at >= g->end) return 0;
	switch (*g->at++)
	{
	case V_FALSE: case V_TRUE:
		return 1;
	case V_NUMBER:
	{
		double v;
		if (g->end - g->at < 8) return 0;
		memcpy(&v, g->at, 8);
		g->at += 8;
		return !key || v == v;                  /* no table has a key that is not a number */
	}
	case V_STRING:
		if (!GotCount(g, &n) || (size_t)(g->end - g->at) < n) return 0;
		g->at += n;
		return 1;
	case V_PIECE:
		return GotCount(g, &n);
	case V_UNIT:
		return !key && GotCount(g, &n);
	case V_SEEN:
		return !key && GotCount(g, &n) && n < g->tables;
	case V_TABLE:
		if (key || depth > KEEP_DEEP || !GotCount(g, &n) || n > (size_t)(g->end - g->at) / 2) return 0;
		g->tables++;
		for (i = 0; i < n; i++)
			if (!GotRight(g, depth, 1) || !GotRight(g, depth + 1, 0)) return 0;
		return 1;
	default:
		return 0;
	}
}

/* Pushes the next value of bytes GotRight() passed. The tables made so far are at index 2, by their
   numbers from 1; the first is the unit's own, whose id and name stay the game's. */
static void GotValue(lua_State *L, Got *g)
{
	unsigned n = 0, i;
	luaL_checkstack(L, 8, "a table too deep to put back");
	switch (*g->at++)
	{
	case V_FALSE: lua_pushboolean(L, 0); break;
	case V_TRUE: lua_pushboolean(L, 1); break;
	case V_NUMBER:
	{
		double v;
		memcpy(&v, g->at, 8);
		g->at += 8;
		lua_pushnumber(L, v);
		break;
	}
	case V_STRING:
		GotCount(g, &n);
		lua_pushlstring(L, (const char *)g->at, n);
		g->at += n;
		break;
	case V_PIECE:
		GotCount(g, &n);
		if (g->u) PushPieceAt(L, g->u->kind, (int)n);     /* nil for a piece the model has no more */
		else lua_pushnil(L);
		break;
	case V_UNIT:
		GotCount(g, &n);
		PushUnit(L, g->u, (int)n);
		break;
	case V_SEEN:
		GotCount(g, &n);
		lua_rawgeti(L, 2, (int)n + 1);
		break;
	default:
	{
		const int own = !g->tables;
		GotCount(g, &n);
		if (own) PushSelf(L, g->u);
		else lua_createtable(L, 0, n < 64 ? (int)n : 64);
		lua_pushvalue(L, -1);
		lua_rawseti(L, 2, (int)++g->tables);
		for (i = 0; i < n; i++)
		{
			int kept;
			GotValue(L, g);
			GotValue(L, g);
			kept = !lua_isnil(L, -2);
			if (kept && own && lua_type(L, -2) == LUA_TSTRING) kept = !Games(lua_tostring(L, -2));
			if (kept) lua_rawset(L, -3);
			else lua_pop(L, 2);
		}
		break;
	}
	}
}

static int RestoreBody(lua_State *L)
{
	Got *g = (Got *)lua_touserdata(L, 1);
	lua_settop(L, 1);
	lua_newtable(L);
	GotValue(L, g);
	return 0;
}

/* The unit's weapon tables as the host makes them: out of a saved game they are plain tables. */
static int DressBody(lua_State *L)
{
	UgUnit *u = (UgUnit *)lua_touserdata(L, 1);
	int i, n;
	lua_settop(L, 0);
	PushSelf(L, u);
	lua_pushliteral(L, "weapons");
	lua_rawget(L, -2);
	if (!lua_istable(L, -1)) return 0;
	n = (int)lua_objlen(L, -1);
	for (i = 1; i <= n && i <= UG_WEAPONS; i++)
	{
		PushWeapon(L, u, i);
		lua_pop(L, 1);
	}
	ArmSelf(L, u);
	return 0;
}

/* A player's shared values, back as they were saved: what a value can be and no more. The
   units are not told (SharedChanged): the game goes on from where it was saved. */
static int RestoreSharedBody(lua_State *L)
{
	Got *g = (Got *)lua_touserdata(L, 1);
	const int player = g->player;
	int count = 0;
	lua_settop(L, 1);
	lua_newtable(L);                            /* 2: the tables GotValue has made, as RestoreBody's */
	g->tables = 1;                              /* not the unit's own table, which the first of a walk is */
	GotValue(L, g);                             /* 3: what the file holds */
	lua_newtable(L);                            /* 4: what is taken of it */
	lua_pushnil(L);
	while (lua_next(L, 3))
	{
		size_t n = 0, m = 0;
		const char *name = lua_type(L, -2) == LUA_TSTRING ? lua_tolstring(L, -2, &n) : NULL;
		const int type = lua_type(L, -1);
		const int good = name && n && n <= MSG_NAME && !memchr(name, 0, n) && count < SHARED_NAMES
			&& (type == LUA_TBOOLEAN || (type == LUA_TNUMBER && lua_tonumber(L, -1) == lua_tonumber(L, -1))
				|| (type == LUA_TSTRING && (lua_tolstring(L, -1, &m), m <= MSG_TEXT)));
		if (good)
		{
			lua_pushvalue(L, -2);
			lua_pushvalue(L, -2);
			lua_rawset(L, 4);
			count++;
		}
		lua_pop(L, 1);
	}
	lua_rawgeti(L, LUA_REGISTRYINDEX, s_shared);
	lua_pushvalue(L, 4);
	lua_rawseti(L, -2, player + 1);
	s_sharedCount[player] = count;
	return 0;
}

/* The bytes are a mark and one whole table: g is at the table's start then, and past it is what follows. */
static int GotWhole(Got *g, const void *from, size_t size)
{
	const unsigned char *const bytes = (const unsigned char *)from;
	memset(g, 0, sizeof *g);
	if (size < 5 || size > KEEP_MOST || memcmp(bytes, KEEP_MARK, 4) || bytes[4] != V_TABLE) return 0;
	g->at = bytes + 4;
	g->end = bytes + size;
	if (!GotRight(g, 0, 0)) return 0;
	g->past = g->at;
	g->at = bytes + 4;
	g->tables = 0;
	return 1;
}

/* What follows the table: all of it is put in the unit, or, cut short or spoiled, none. */
static int GotRest(Got g, UgUnit *u)
{
	unsigned count, said, id, piece, i;
	const unsigned char *landed;
	g.at = g.past;
	if (g.at >= g.end || *g.at++ != KEEP_LANDED || !GotCount(&g, &count) || count > MAX_CARRIED || (size_t)(g.end - g.at) < count * 9) return 0;
	landed = g.at;
	g.at += count * 9;
	if (g.at >= g.end || *g.at++ != KEEP_HARD || !GotCount(&g, &said) || said > UG_HARDPOINTS || (size_t)(g.end - g.at) != said * 6) return 0;
	for (i = 0; i < said; i++)
	{
		signed char v[2];
		GotCount(&g, &id);
		memcpy(v, g.at, 2);
		g.at += 2;
		u->said[i].id = (int)(id % UG_UNIT_IDS);
		u->said[i].since = u->ticks;
		u->said[i].targetable = v[0] > 0 ? 1 : v[0] < 0 ? -1 : 0;
		u->said[i].bar = v[1] > 0 ? 1 : v[1] < 0 ? -1 : 0;
	}
	u->saidCount = (int)said;
	g.at = landed;
	u->landedCount = 0;
	if (count && !u->landed) u->landed = (Landed *)calloc(MAX_CARRIED, sizeof *u->landed);
	for (i = 0; u->landed && i < count; i++)
	{
		Landed *l = &u->landed[u->landedCount++];
		GotCount(&g, &id);
		GotCount(&g, &piece);
		l->id = (int)(id % UG_UNIT_IDS);
		l->piece = (int)piece;
		l->made = *g.at++ != 0;
		l->name[0] = 0;
	}
	return 1;
}

void UG UgHostRestore(UgUnit *u, const void *from, size_t size)
{
	Got g;
	if (!u || !s_L || u->gone || u->self == LUA_NOREF) return;
	u->loaded = 1;
	u->mountedQuiet = 1;
	u->orderSeen = 0;
	if (!from || !size) return;
	if (!GotWhole(&g, from, size) || !GotRest(g, u))
	{
		Report(u->kind, "the saved game's copy of the unit's table is not whole: the unit starts without it");
		return;
	}
	g.u = u;
	Protected(RestoreBody, &g, u->kind);
	Protected(DressBody, u, u->kind);
}

void UG UgHostRestoreShared(int player, const void *from, size_t size)
{
	Got g;
	if (!s_L || player < 0 || player >= LC_MAX_PLAYERS || !from) return;
	if (!GotWhole(&g, from, size))
	{
		Log("[Units] the saved game's copy of a player's shared values is not whole: they start empty");
		return;
	}
	g.player = player;
	Protected(RestoreSharedBody, &g, NULL);
}

static int LoadedBody(lua_State *L)
{
	UgUnit *u = (UgUnit *)lua_touserdata(L, 1);
	Thread *t;
	lua_settop(L, 0);
	if (!PushCallback(L, u->kind, "Loaded")) return 0;
	PushSelf(L, u);
	t = NewThread(L, u, 1);
	if (t) Resume(u, t);                        /* alone: a thread Create left waiting may have an earlier slot */
	return 0;
}

/* ---------------------------------------------------------------------------------- reload */

/* After a reload: the unit goes on through script:Reloaded, with all it kept, or starts again through
   Create, its pieces at rest and its table emptied. */
static int RestartBody(lua_State *L)
{
	UgUnit *u = (UgUnit *)lua_touserdata(L, 1);
	const int reload = PushCallback(L, u->kind, "Reloaded");
	Thread *t;
	lua_settop(L, 0);
	PushSelf(L, u);
	lua_rawgeti(L, LUA_REGISTRYINDEX, u->kind->meta);
	lua_setmetatable(L, -2);
	if (!reload)
	{
		memset(u->shots, 0, sizeof u->shots);
		GAME(G->rest(u->unit));
		lua_pushnil(L);
		while (lua_next(L, 1))
		{
			lua_pop(L, 1);
			lua_pushvalue(L, -1);
			lua_pushnil(L);
			lua_rawset(L, 1);
		}
		FillSelf(L, u);
		ArmSelf(L, u);
	}
	lua_settop(L, 0);
	if (!PushCallback(L, u->kind, reload ? "Reloaded" : "Create")) return 0;
	PushSelf(L, u);
	t = NewThread(L, u, 1);
	if (t) Slice(u);
	return 0;
}

int UG UgHostReloadKind(int kind)
{
	Kind *k = KindOf(kind);
	Loading l;
	size_t size = 0;
	void *data;
	UgUnit *u, *next;
	int ok;
	if (!k || !s_L) return 0;
	if (k->data) G->release(k->data);
	k->data = NULL;
	data = ReadKind(k->name, &size);
	if (!data)
	{
		Report(k, "its file is not there any more; the units go on as they were");
		return 0;
	}
	ok = LoadFile(k, &l, data, size);
	G->release(data);
	if (!ok) return 0;
	Adopt(k, &l);
	for (u = k->units; u; u = u->next)
	{   /* the hardpoints may be others now: what is on them is found again, and told to no one */
		free(u->mounted);
		u->mounted = NULL;
		u->mountedQuiet = 1;
		memset(u->hardHas, 0, sizeof u->hardHas);
		u->saidCount = 0;
		u->orderSeen = 0;
	}
	k->errors = 0;
	for (u = k->units; u; u = next)
	{
		next = u->next;
		KillAll(u);
		DropTweens(u, -1, 0, 0);
		Enter(u, RestartBody, u);
		Left(u);
	}
	return 1;
}

/* ---------------------------------------------------------------------------------- start and stop */

int UG UgHostStart(const UgGame *game)
{
	if (s_L) return 1;
	G = game;
	s_easing = s_including = 0;
	s_errorCount = s_errorNext = s_newsCount = 0;
	s_ms = s_msWindow = s_msPerTick = 0;
	s_windowAt = game->gameTime();
	s_L = s_cur = LcNewState(&s_guard, MEMORY_LIMIT, "ran too long without waiting and was stopped");
	if (!s_L) return 0;
	memset(s_sharedCount, 0, sizeof s_sharedCount);
	lua_atpanic(s_L, Panic);
	if (!Protected(Prepare, NULL, NULL))
	{
		lua_close(s_L);
		s_L = s_cur = NULL;
		return 0;
	}
	return 1;
}

int UG UgHostStarted(void) { return s_L != NULL; }

void UG UgHostStop(void)
{
	int i;
	if (!s_L) return;
	for (i = 0; i < s_kindCount; i++)
		if (s_kinds[i]) FreeKind(i + 1);
	lua_close(s_L);
	s_L = s_cur = NULL;
	s_unit = NULL;
	s_thread = NULL;
	s_loading = NULL;
	s_kindCount = s_unitCount = s_threadCount = 0;
	s_guard.memory = 0;
}

/* ---------------------------------------------------------------------------------- from another machine */

typedef struct Arrival { const unsigned char *bytes; int size; } Arrival;

static int ReceiveBody(lua_State *L)
{
	const Arrival *a = (const Arrival *)lua_touserdata(L, 1);
	lua_settop(L, 0);
	Arrive(L, a->bytes, a->size);
	return 0;
}

void UG UgHostReceive(const unsigned char *bytes, size_t size)
{
	Arrival a;
	if (!s_L || !bytes || size < 3 || size > UG_MESSAGE) return;
	a.bytes = bytes;
	a.size = (int)size;
	Protected(ReceiveBody, &a, NULL);
}

int UG UgHostSender(const unsigned char *bytes, size_t size)
{
	unsigned short from = 0;
	if (!bytes || size < 3) return 0;
	memcpy(&from, bytes + 1, 2);
	return from;
}

int UG UgHostBegun(const UgUnit *u, int id, unsigned char out[UG_BEGUN])
{
	Wire w;
	w.size = w.over = 0;
	PutByte(&w, M_BUILDS);
	PutWord(&w, u->id);
	PutWord(&w, id);
	memcpy(out, w.bytes, UG_BEGUN);
	return w.size;
}

int UG UgHostReplaces(const unsigned char *later, size_t laterSize, const unsigned char *earlier, size_t earlierSize)
{   /* the kind of message, the sender's number, then the name behind its length */
	size_t n;
	if (laterSize < 4 || earlierSize < 4 || later[0] != M_SHARED || earlier[0] != M_SHARED) return 0;
	n = 1 + (size_t)later[3];
	return laterSize >= 3 + n && earlierSize >= 3 + n && !memcmp(later + 3, earlier + 3, n);
}

/* ---------------------------------------------------------------------------------- for the player */

int UG UgHostNews(char *line, size_t size)
{
	if (!s_newsCount) return 0;
	Copy(line, size, s_news[0]);
	memmove(s_news[0], s_news[1], sizeof s_news[0] * (MAX_NEWS - 1));
	s_newsCount--;
	return 1;
}

int UG UgHostErrors(int i, UgError *e)
{
	if (i < 0 || i >= s_errorCount) return 0;
	*e = s_errors[((s_errorNext - 1 - i) % MAX_ERRORS + MAX_ERRORS) % MAX_ERRORS];
	return 1;
}

void UG UgHostTime(UgTime *t)
{
	int i;
	memset(t, 0, sizeof *t);
	t->msPerTick = s_msPerTick;
	t->units = s_unitCount;
	t->threads = s_threadCount;
	t->memory = s_guard.memory;
	for (i = 0; i < s_kindCount; i++)
		if (s_kinds[i] && s_kinds[i]->state == K_RUNS) t->kinds++;
}
#endif
