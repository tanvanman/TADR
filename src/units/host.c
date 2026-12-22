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
#define MEMORY_LIMIT (128u << 20)               /* all the unit scripts' Lua memory */
#define BUDGET 1000000                          /* Lua instructions in one call */
#define TICKS 30.0                              /* a game second */
#define ANGLE (65536.0 / 360.0)                 /* a degree, in the engine's turn of 65536 */
#define LINEAR 163840.0                         /* what a .bos writes as [1]: 2.5 map pixels of 65536 */
#define REACH 13000.0                             /* the farthest move, which LINEAR still keeps in 32 bits */
#define FAST 1000000.0                          /* the fastest turn, degrees a second */

enum { T_FREE, T_READY, T_SLEEP, T_TURN, T_MOVE, T_RUNNING };
typedef struct Thread
{
	lua_State *co;
	int ref;                                    /* keeps the coroutine */
	int tags;                                   /* the set it listens for, or LUA_NOREF */
	int state, wake, piece, axis;               /* axis -1: any of the three */
	unsigned callback;                          /* who gets its result */
	char started, dying;
} Thread;

enum { EASE_LINEAR, EASE_IN, EASE_OUT, EASE_INOUT, EASE_FUNCTION };
typedef struct Tween { int piece, axis, turn, from, start, ticks, ease, fn; double delta; } Tween;

enum { K_FAILED, K_RUNS, K_STOPPED };           /* stopped: it ran, and is off until its file is loaded again */
typedef struct Kind
{
	char name[32];
	int number, state, errors;
	int env, script, meta;                      /* its globals, its table, its units' metatable */
	int pieces;                                 /* name -> piece, and number + 1 -> piece */
	int pieceCount;
	char **pieceNames;
	struct UgUnit *units;
} Kind;

struct UgUnit
{
	Kind *kind;
	void *unit;
	int id, self;
	int ticks;                                  /* of this unit: script time */
	int entered, gone;
	int shots[UG_WEAPONS];                      /* fired by each weapon: its flares take turns */
	Thread threads[UG_THREADS];
	int threadCount;
	Tween *tweens;
	int tweenCount, tweenRoom;
	struct UgUnit *next, *prev;
};

typedef struct Piece { int kind, index; } Piece;

static const UgGame *G;
static lua_State *s_L;                          /* the state; and the one running now, a thread's or it */
static lua_State *s_cur;
static UgUnit *s_unit;                          /* whose script runs now */
static Thread *s_thread;                        /* and in which thread, if in one */
static Kind *s_loading;                         /* whose file runs now */
static int s_loadScript, s_loadEnv;             /* what it gave TA.UnitScript; its globals */
static Kind *s_kinds[MAX_KINDS];
static int s_kindCount, s_unitCount, s_threadCount;
static LcGuard s_guard;                         /* core.h: the scripts' memory, time, depth and lines */
static int s_owned;                             /* in the registry: the units' threads, which no script resumes */
static const LcFpu *s_fpu;                      /* the game's settings, kept by the protected call in progress */
static int s_easing;                            /* a timed move's own curve is being asked */
static int s_including;                         /* files that include the one being read */
static int s_selves, s_methods, s_pieceMeta, s_xpcall;  /* in the registry */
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
   an explosion's debris must fly the same. Lua's is put back after. */
#define GAME(call) do { LcFpu lua_; LcFpuLeave(s_fpu); call; LcFpuEnter(&lua_); } while (0)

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

static int IsPiece(lua_State *L, int i)
{
	int is = 0;
	if (lua_type(L, i) == LUA_TUSERDATA && lua_getmetatable(L, i))
	{
		lua_rawgeti(L, LUA_REGISTRYINDEX, s_pieceMeta);
		is = lua_rawequal(L, -1, -2);
		lua_pop(L, 2);
	}
	return is;
}

static int PieceOf(lua_State *L, int i, const UgUnit *u)
{
	const Piece *p;
	if (!IsPiece(L, i)) luaL_argerror(L, i, "a piece from TA.Pieces is expected");
	p = (const Piece *)lua_touserdata(L, i);
	if (p->kind != u->kind->number) luaL_argerror(L, i, "this piece is another unit kind's");
	return p->index;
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
	for (i = 0; i < UG_THREADS; i++) Kill(u, &u->threads[i]);
}

/* A thread of u for the function and nargs arguments on L's top, which it takes. The coroutine is
   left on L; NULL, and nothing left, when the unit has UG_THREADS. Its body is xpcall itself, so an
   error inside is caught with its traceback where it happened. */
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
	t->started = t->dying = 0;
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
static int U_Turning(lua_State *L) { return IsBusy(L, 1); }
static int U_Moving(lua_State *L) { return IsBusy(L, 0); }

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
	static const char *const words[] = { "vtol", "thrust", "wake", "smoke", "blacksmoke", "bubbles", NULL };
	static const int types[] = { 0, 1, 2, 257, 258, 259 };
	UgUnit *u = Self(L);
	const int piece = PieceOf(L, 2, u);
	const int type = types[luaL_checkoption(L, 3, NULL, words)];
	GAME(G->emit(u->unit, piece, type));
	return 0;
}

/* COB's HEALTH and BUILD_PERCENT_LEFT, as 0 to 1 */
static int Value(lua_State *L, int id)
{
	UgUnit *u = Self(L);
	int v;
	GAME(v = G->value(u->unit, id));
	lua_pushnumber(L, v / 100.0);
	return 1;
}
static int U_Health(lua_State *L) { return Value(L, 4); }
static int U_BuildLeft(lua_State *L) { return Value(L, 17); }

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
	for (i = 0; i < UG_THREADS; i++)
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
	for (k = 0; k < UG_THREADS; k++)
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

static int U_Running(lua_State *L)
{
	UgUnit *u = Self(L);
	const Thread *t = ThreadOf(L, u, 2);
	lua_pushboolean(L, t && !t->dying);
	return 1;
}

static const luaL_Reg METHODS[] = {
	{ "Turn", U_Turn }, { "Move", U_Move }, { "Spin", U_Spin }, { "StopSpin", U_StopSpin },
	{ "Show", U_Show }, { "Hide", U_Hide }, { "Cache", U_Cache }, { "DontCache", U_DontCache },
	{ "Shade", U_Shade }, { "DontShade", U_DontShade },
	{ "WaitTurn", U_WaitTurn }, { "WaitMove", U_WaitMove }, { "Turning", U_Turning }, { "Moving", U_Moving },
	{ "PiecePosition", U_PiecePosition }, { "PieceAngle", U_PieceAngle }, { "PieceOffset", U_PieceOffset }, { "Explode", U_Explode }, { "Emit", U_Emit },
	{ "Health", U_Health }, { "BuildLeft", U_BuildLeft },
	{ "Start", U_Start }, { "Signal", U_Signal }, { "Listen", U_Listen }, { "Unlisten", U_Unlisten }, { "Restart", U_Restart },
	{ "Stop", U_Stop }, { "Running", U_Running },
	{ NULL, NULL } };

/* ---------------------------------------------------------------------------------- TA */

static Kind *KindHere(lua_State *L)
{
	Kind *k = s_loading ? s_loading : s_unit ? s_unit->kind : NULL;
	if (!k) luaL_error(L, "there is no unit script here");
	return k;
}

/* TA.UnitScript{ ... }: the file's one description of its unit kind, and the table of its callbacks */
static int T_UnitScript(lua_State *L)
{
	if (!s_loading) return luaL_error(L, "TA.UnitScript is called while the file loads");
	if (s_loadScript != LUA_NOREF) return luaL_error(L, "TA.UnitScript is called once in a file");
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

/* TA.Pieces("a", "b", ...) --> a, b, ... */
static int T_Pieces(lua_State *L)
{
	Kind *k = KindHere(L);
	const int n = lua_gettop(L);
	int i;
	luaL_checkstack(L, n, "too many pieces");
	for (i = 1; i <= n; i++) PushPiece(L, k, luaL_checkstring(L, i));
	return n;
}

/* TA.PieceList("turret%d", 8) --> { turret1 .. turret8 } */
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

/* TA.Include("scripts/common/x.lua"): runs it with this file's globals, and gives what it returns */
static int T_Include(lua_State *L)
{
	const char *path = luaL_checkstring(L, 1);
	size_t size = 0;
	void *data;
	int bad;
	if (!s_loading) return luaL_error(L, "TA.Include is called while the file loads");
	if (_strnicmp(path, "scripts/", 8) || strchr(path, '\\') || !LcInsideGame(path))
		return luaL_argerror(L, 1, "only files under scripts/ can be read");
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

/* TA.Sleep(seconds): at least to the next tick */
static int T_Sleep(lua_State *L)
{
	Thread *t;
	const double seconds = Number(L, 1);
	int ticks, yielded;
	if (seconds < 0 || seconds > 86400) return luaL_argerror(L, 1, "0 to 86400 seconds");
	t = Waiter(L, "TA.Sleep");
	ticks = (int)(seconds * TICKS + 1e-6);
	yielded = lua_yield(L, 0);                  /* fails where it cannot: the thread is said to sleep only once it does */
	t->state = T_SLEEP;
	t->wake = s_unit->ticks + (ticks > 1 ? ticks : 1);
	return yielded;
}

/* TA.Random(low, high): a whole number from low to high, from the game's own draw */
static int T_Random(lua_State *L)
{
	const double low = floor(Number(L, 1)), high = floor(Number(L, 2));
	if (!s_unit) return luaL_error(L, "TA.Random is the game's own draw: it is called in a callback or a thread, not while the file loads");
	if (low < -1e9 || high > 1e9 || high < low) return luaL_error(L, "TA.Random(low, high) takes whole numbers, low first");
	{
		int drawn;
		GAME(drawn = G->random((int)(high - low) + 1));
		lua_pushnumber(L, low + drawn);
	}
	return 1;
}

static int T_GameTime(lua_State *L) { lua_pushnumber(L, G->gameTime()); return 1; }

static int T_Log(lua_State *L)
{
	const Kind *k = s_loading ? s_loading : s_unit ? s_unit->kind : NULL;
	Log("[Units] %s: %s", k ? k->name : "", LcLine(L));
	return 0;
}

static const luaL_Reg LIBRARY[] = {
	{ "UnitScript", T_UnitScript }, { "Pieces", T_Pieces }, { "PieceList", T_PieceList }, { "Include", T_Include },
	{ "Sleep", T_Sleep }, { "Random", T_Random }, { "GameTime", T_GameTime }, { "Log", T_Log },
	{ NULL, NULL } };

/* What is written in Lua. It is given the table of the units' threads.
   coroutine.resume: a unit's thread is the host's to run; resumed by a script it would run outside
   its slot, and the host would then resume what is no longer as it left it. */
static const char PRELUDE[] =
	"local owned = ...\n"
	"local Sleep, GameTime, resume, error = TA.Sleep, TA.GameTime, coroutine.resume, error\n"
	"function coroutine.resume(thread, ...)\n"
	"	if owned[thread] then error('a thread of a unit is run by the game: Start, Stop and Signal are what a script has for it', 2) end\n"
	"	return resume(thread, ...)\n"
	"end\n"
	"function TA.WaitUntil(test, seconds)\n"
	"	local limit = seconds and GameTime() + seconds\n"
	"	while true do\n"
	"		if test() then return true end\n"
	"		if limit and GameTime() >= limit then return false end\n"
	"		Sleep(0)\n"
	"	end\n"
	"end\n";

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
	for (i = 0; LIBRARY[i].name; i++) { lua_pushcfunction(L, LIBRARY[i].func); lua_setfield(L, -2, LIBRARY[i].name); }
	lua_setglobal(L, "TA");
	lua_pushcfunction(L, T_Log);
	lua_setglobal(L, "print");
	lua_newtable(L);                            /* a unit's thread -> true, for as long as a script holds it */
	lua_newtable(L);
	lua_pushliteral(L, "k");
	lua_setfield(L, -2, "__mode");
	lua_setmetatable(L, -2);
	lua_pushvalue(L, -1);
	s_owned = luaL_ref(L, LUA_REGISTRYINDEX);
	if (luaL_loadbuffer(L, PRELUDE, sizeof PRELUDE - 1, "=TA")) return lua_error(L);
	lua_insert(L, -2);
	lua_call(L, 1, 0);

	lua_newtable(L);                            /* a unit's table -> the unit, while the unit lives */
	lua_newtable(L);
	lua_pushliteral(L, "k");
	lua_setfield(L, -2, "__mode");
	lua_setmetatable(L, -2);
	s_selves = luaL_ref(L, LUA_REGISTRYINDEX);
	lua_newtable(L);
	for (i = 0; METHODS[i].name; i++) { lua_pushcfunction(L, METHODS[i].func); lua_setfield(L, -2, METHODS[i].name); }
	s_methods = luaL_ref(L, LUA_REGISTRYINDEX);
	lua_newtable(L);
	lua_pushcfunction(L, PieceText);
	lua_setfield(L, -2, "__tostring");
	Lock(L);
	s_pieceMeta = luaL_ref(L, LUA_REGISTRYINDEX);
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

typedef struct Loading { Kind *k; const void *data; size_t size; int env, script, meta; } Loading;

/* The file run in globals of its own, and the kind's three tables made of it. */
static int LoadBody(lua_State *L)
{
	Loading *l = (Loading *)lua_touserdata(L, 1);
	Kind *k = l->k;
	char path[64];
	int bad;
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
	if (s_loadScript == LUA_NOREF) return luaL_error(L, "the file never called TA.UnitScript");
	l->script = s_loadScript;
	s_loadScript = LUA_NOREF;

	lua_rawgeti(L, LUA_REGISTRYINDEX, l->script);       /* script: what it lacks, the methods have */
	lua_newtable(L);
	lua_rawgeti(L, LUA_REGISTRYINDEX, s_methods);
	lua_setfield(L, -2, "__index");
	Lock(L);
	lua_setmetatable(L, -2);
	lua_newtable(L);                                    /* a unit: what it lacks, the script has */
	lua_pushvalue(L, -2);
	lua_setfield(L, -2, "__index");
	Lock(L);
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
	Loading l;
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
	k->env = k->script = k->meta = k->pieces = LUA_NOREF;
	k->pieceCount = count;
	for (i = 0; i < count; i++)
	{
		k->pieceNames[i] = _strdup(pieces[i] ? pieces[i] : "");
		if (!k->pieceNames[i]) { k->pieceCount = i; break; }
	}
	s_kinds[slot] = k;
	if (slot == s_kindCount) s_kindCount++;
	if (LoadFile(k, &l, data, size))
	{
		k->env = l.env;
		k->script = l.script;
		k->meta = l.meta;
		k->state = K_RUNS;
	}
	G->release(data);
	return k->number;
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

/* ---------------------------------------------------------------------------------- units */

/* self.weapons: the unit's own copy of the script's list, each entry with its number. */
static void PushWeapons(lua_State *L, const Kind *k)
{
	int i, n;
	lua_newtable(L);
	lua_rawgeti(L, LUA_REGISTRYINDEX, k->script);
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
		lua_rawseti(L, -3, i);
	}
	lua_pop(L, 1);
}

/* The fields a unit's table has from the host. The table is on top. */
static void FillSelf(lua_State *L, const UgUnit *u)
{
	lua_pushinteger(L, u->id);
	lua_setfield(L, -2, "id");
	lua_pushstring(L, u->kind->name);
	lua_setfield(L, -2, "name");
	PushWeapons(L, u->kind);
	lua_setfield(L, -2, "weapons");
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
	return u;
}

static void Release(UgUnit *u)
{
	lua_State *L = s_L;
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

void UG UgHostDropKind(int kind)
{
	Kind *k = KindOf(kind);
	if (!k) return;
	while (k->units) Release(k->units);
	Unref(&k->env);
	Unref(&k->script);
	Unref(&k->meta);
	Unref(&k->pieces);
	FreeKindNames(k);
	s_kinds[kind - 1] = NULL;
	free(k);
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
	lua_remove(L, -2);
	lua_remove(L, -2);
}

enum { S_PLAIN, S_AIM, S_FIRE, S_CLEARED, S_ROCK, S_HIT, S_RELOAD };
static const struct Started { const char *cob, *lua; int how, weapon; } STARTED[] = {
	{ "Create", "Create", S_PLAIN, 0 },
	{ "Activate", "Activate", S_PLAIN, 0 }, { "Deactivate", "Deactivate", S_PLAIN, 0 },
	{ "StartMoving", "StartMoving", S_PLAIN, 0 }, { "StopMoving", "StopMoving", S_PLAIN, 0 },
	{ "AimPrimary", "Aim", S_AIM, 1 }, { "AimSecondary", "Aim", S_AIM, 2 }, { "AimTertiary", "Aim", S_AIM, 3 },
	{ "FirePrimary", "Fire", S_FIRE, 1 }, { "FireSecondary", "Fire", S_FIRE, 2 }, { "FireTertiary", "Fire", S_FIRE, 3 },
	{ "TargetCleared", "TargetCleared", S_CLEARED, 0 },
	{ "RockUnit", "Rock", S_ROCK, 0 }, { "HitByWeapon", "HitByWeapon", S_HIT, 0 },
	{ "SetMaxReloadTime", "SetMaxReloadTime", S_RELOAD, 0 } };

enum { Q_FROM, Q_AIMFROM, Q_SWEET, Q_KILLED };
static const struct Queried { const char *cob, *lua; int how, weapon; } QUERIED[] = {
	{ "QueryPrimary", "FireFrom", Q_FROM, 1 }, { "QuerySecondary", "FireFrom", Q_FROM, 2 }, { "QueryTertiary", "FireFrom", Q_FROM, 3 },
	{ "AimFromPrimary", "AimFrom", Q_AIMFROM, 1 }, { "AimFromSecondary", "AimFrom", Q_AIMFROM, 2 }, { "AimFromTertiary", "AimFrom", Q_AIMFROM, 3 },
	{ "SweetSpot", "SweetSpot", Q_SWEET, 0 }, { "Killed", "Killed", Q_KILLED, 0 } };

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
		if (!PushCallback(L, k, s->lua)) return -1;
		PushSelf(L, u);
		PushWeapon(L, u, a[0] >= 0 && a[0] < UG_WEAPONS ? a[0] + 1 : 1);
		return 2;
	case S_ROCK: case S_HIT:
		if (!PushCallback(L, k, s->lua))
		{   /* COB's RockUnit(x, z) */
			if (!PushCallback(L, k, s->cob)) return -1;
			PushSelf(L, u);
			lua_pushnumber(L, Degrees(a[0]));
			lua_pushnumber(L, Degrees(a[1]));
			return 3;
		}
		PushSelf(L, u);
		lua_pushnumber(L, s->how == S_ROCK ? Direction(-(double)a[1], -(double)a[0]) : Direction(a[1], a[0]));
		lua_pushnumber(L, Degrees(a[0]));           /* and the two tilts COB's script gets, about x and z */
		lua_pushnumber(L, Degrees(a[1]));
		return 4;
	case S_RELOAD:
		if (!PushCallback(L, k, s->lua)) return -1;
		PushSelf(L, u);
		lua_pushnumber(L, a[0] / 1000.0);
		return 2;
	default:
		if (!PushCallback(L, k, s->lua)) return -1;
		PushSelf(L, u);
		return 1;
	}
}

static void Slice(UgUnit *u);

static int CallBody(lua_State *L)
{
	Asked *q = (Asked *)lua_touserdata(L, 1);
	UgUnit *u = q->u;
	int args[4] = { 0, 0, 0, 0 }, i, nargs;
	const struct Started *s = NULL;
	Thread *t;
	lua_settop(L, 0);
	for (i = 0; i < (int)(sizeof STARTED / sizeof STARTED[0]) && !s; i++)
		if (!strcmp(q->name, STARTED[i].cob)) s = &STARTED[i];
	if (!s) return 0;
	for (i = 0; i < 4 && i < q->argc; i++) args[i] = q->args[i];
	nargs = PushStarted(L, u, s, args);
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
	if (!u || !s_L || u->gone || u->kind->state != K_RUNS) return 0;
	q.u = u; q.name = name; q.argc = args ? argc : 0; q.args = args; q.callback = callback; q.now = now; q.result = 0; q.io = NULL;
	u->entered++;
	Protected(CallBody, &q, u->kind);
	u->entered--;
	Left(u);
	return q.result;
}

/* A piece the script gave, for this unit; -1 if it is none, which is said. */
static int PieceGiven(lua_State *L, const UgUnit *u, const char *from)
{
	char why[96];
	if (u->gone) return -1;
	if (IsPiece(L, -1))
	{
		const Piece *p = (const Piece *)lua_touserdata(L, -1);
		if (p->kind == u->kind->number && G->hasPiece(u->unit, p->index)) return p->index;
	}
	_snprintf(why, sizeof why - 1, "%s must give a piece of this unit; the model's first is used", from);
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
	int i, piece;
	lua_settop(L, 0);
	for (i = 0; i < (int)(sizeof QUERIED / sizeof QUERIED[0]) && !s; i++)
		if (!strcmp(q->name, QUERIED[i].cob)) s = &QUERIED[i];
	if (!s) return 0;
	switch (s->how)
	{
	case Q_FROM: case Q_AIMFROM:
		q->io[0] = 0;                           /* the safe answer: the model's first piece */
		if (PushCallback(L, k, s->lua))
		{
			PushSelf(L, u);
			PushWeapon(L, u, s->weapon);
			q->result = 1;
			if (!CallNow(L, u, u->kind, 2, 1)) return 0;
		}
		else
		{
			PushWeapon(L, u, s->weapon);
			lua_pushstring(L, s->how == Q_FROM ? "flares" : "turret");
			lua_rawget(L, -2);                  /* raw: no function of the script's runs outside a call's budget */
			if (s->how == Q_FROM && lua_istable(L, -1) && lua_objlen(L, -1))
				lua_rawgeti(L, -1, u->shots[s->weapon - 1] % (int)lua_objlen(L, -1) + 1);     /* the flares take turns */
			else if (lua_isnil(L, -1) || (s->how == Q_FROM && !IsPiece(L, -1)))
			{
				lua_settop(L, 0);
				if (!PushCallback(L, k, s->cob)) return 0;
				PushSelf(L, u);
				q->result = 1;
				if (!CallNow(L, u, u->kind, 1, 1)) return 0;
			}
			q->result = 1;
		}
		piece = PieceGiven(L, u, s->lua);
		if (piece >= 0) q->io[0] = piece;
		return 0;
	case Q_SWEET:
		if (!PushCallback(L, k, s->lua)) return 0;
		PushSelf(L, u);
		q->result = 1;
		q->io[0] = 0;
		if (!CallNow(L, u, u->kind, 1, 1)) return 0;
		piece = PieceGiven(L, u, s->lua);
		if (piece >= 0) q->io[0] = piece;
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
	if (!u || !s_L || u->gone || u->kind->state != K_RUNS) return 0;
	memcpy(kept, io, sizeof kept);
	q.u = u; q.name = name; q.argc = 0; q.args = NULL; q.callback = 0; q.now = 1; q.result = 0; q.io = io;
	u->entered++;
	Protected(QueryBody, &q, u->kind);
	u->entered--;
	Left(u);
	if (!q.result) memcpy(io, kept, sizeof kept);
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
	default: return 0;
	}
}

/* One pass over the unit's threads in the order of their slots, each that is due run once: COB's
   own turn (0x4B0D7F). A thread takes the lowest free slot, as COB's does (0x4B08C0), so one started
   in the pass runs in it when its slot comes after its starter's, and at the next tick otherwise. */
static void Slice(UgUnit *u)
{
	int i;
	for (i = 0; i < UG_THREADS && !u->gone; i++)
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

void UG UgHostTick(UgUnit *u)
{
	int i, due;
	if (!u || !s_L || u->gone) return;
	u->ticks++;
	due = u->tweenCount;
	for (i = 0; i < UG_THREADS && !due && u->threadCount; i++)
		due = u->threads[i].state != T_FREE && Due(u, &u->threads[i]);
	if (due && u->kind->state == K_RUNS)        /* stopped: its threads and its moves in time wait for the file */
	{
		u->entered++;
		Protected(TickBody, u, u->kind);
		u->entered--;
		if (u->gone) { Left(u); return; }
	}
	G->step(u->unit);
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

/* ---------------------------------------------------------------------------------- reload */

/* After a reload: the unit goes on through script:Reload, with all it kept, or starts again through
   Create, its pieces at rest and its table emptied. */
static int RestartBody(lua_State *L)
{
	UgUnit *u = (UgUnit *)lua_touserdata(L, 1);
	const int reload = PushCallback(L, u->kind, "Reload");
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
	}
	lua_settop(L, 0);
	if (!PushCallback(L, u->kind, reload ? "Reload" : "Create")) return 0;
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
	data = ReadKind(k->name, &size);
	if (!data)
	{
		Report(k, "its file is not there any more; the units go on as they were");
		return 0;
	}
	ok = LoadFile(k, &l, data, size);
	G->release(data);
	if (!ok) return 0;
	Unref(&k->env);
	Unref(&k->script);
	Unref(&k->meta);
	k->env = l.env;
	k->script = l.script;
	k->meta = l.meta;
	k->state = K_RUNS;
	k->errors = 0;
	for (u = k->units; u; u = next)
	{
		next = u->next;
		KillAll(u);
		DropTweens(u, -1, 0, 0);
		u->entered++;
		Protected(RestartBody, u, k);
		u->entered--;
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
		if (s_kinds[i]) UgHostDropKind(i + 1);
	lua_close(s_L);
	s_L = s_cur = NULL;
	s_unit = NULL;
	s_thread = NULL;
	s_loading = NULL;
	s_kindCount = s_unitCount = s_threadCount = 0;
	s_guard.memory = 0;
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
