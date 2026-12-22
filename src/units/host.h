#ifndef UNITS_HOST_H
#define UNITS_HOST_H
/* Runs the units' Lua scripts: one Lua state for all of them, a table a unit, a coroutine a thread.
   Plain C that knows nothing of the game: what a script reads or changes goes through the UgGame
   functions the game fills in, in the engine's own numbers. One thread at a time: the game's, and
   the loader's while a level loads. */
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define UG __cdecl

enum { UG_SHOWN = 1, UG_CACHED = 2, UG_SHADED = 4 };            /* a piece's flags */
enum { UG_THREADS = 64 };                                       /* of one unit */
enum { UG_WEAPONS = 3 };                                        /* the engine's slots */

typedef struct UgGame
{
	void (UG *log)(const char *line);
	void *(UG *read)(const char *path, size_t *size);           /* scripts/NAME.lua and what it includes */
	void (UG *release)(void *data);
	double (UG *gameTime)(void);                                /* seconds of play */
	int (UG *random)(int n);                                    /* 0 .. n - 1, the game's own draw */

	/* A unit's pieces. unit: what UgHostCreate was given. An angle is 65536 a turn, a distance 65536
	   a map pixel, a speed either of them a second. now: at once, whatever the speed */
	int (UG *hasPiece)(void *unit, int piece);
	void (UG *turn)(void *unit, int piece, int axis, int angle, int speed, int now);
	void (UG *move)(void *unit, int piece, int axis, int distance, int speed, int now);
	void (UG *spin)(void *unit, int piece, int axis, int speed, int acceleration);
	void (UG *stopSpin)(void *unit, int piece, int axis, int deceleration);
	void (UG *setFlag)(void *unit, int piece, int flag, int on);
	int (UG *angle)(void *unit, int piece, int axis);
	int (UG *offset)(void *unit, int piece, int axis);
	int (UG *turning)(void *unit, int piece, int axis);
	int (UG *moving)(void *unit, int piece, int axis);
	void (UG *rest)(void *unit);                                /* every piece as the model was made */
	void (UG *step)(void *unit);                                /* one tick of what turns and moves */
	int (UG *piecePosition)(void *unit, int piece, double xyz[3]);  /* on the map; 0: it cannot be told */
	void (UG *explode)(void *unit, int piece, int flags);       /* COB's EXPLODE flags */
	void (UG *emit)(void *unit, int piece, int type);           /* COB's EMIT_SFX types */
	int (UG *value)(void *unit, int id);                        /* COB's GET, without operands */
	void (UG *answer)(void *unit, unsigned callback, int value); /* a start's result, to who asked the unit for it */
} UgGame;

typedef struct UgUnit UgUnit;

int UG UgHostStart(const UgGame *game);                         /* 0: no memory for it */
void UG UgHostStop(void);                                       /* every kind and unit is forgotten */
int UG UgHostStarted(void);

/* A unit kind: scripts/NAME.lua, read and run once. pieces: its pieces' names in the game's order.
   0 when there is no such file; else the kind's number, also for a file that failed, which
   UgHostReloadKind reads again. */
int UG UgHostLoadKind(const char *name, const char *const *pieces, int count);
int UG UgHostKindRuns(int kind);                                /* its file loaded: units of it can be made */
const char *UG UgHostKindName(int kind);                        /* NULL: no kind has the number */
void UG UgHostDropKind(int kind);                               /* with its units */
/* Reads the file again. 1: the new one runs, and every unit of the kind has been started afresh, or
   passed to the script's Reload. 0: it failed, and the units go on as they were. */
int UG UgHostReloadKind(int kind);

/* id: the unit's number in the game. NULL: no memory, or the kind does not run. */
UgUnit *UG UgHostCreate(int kind, void *unit, int id);
void UG UgHostDestroy(UgUnit *u);

/* What the engine asks of a unit's script, by the name the engine has for it (COB's).
   Call: started as a thread, which first runs at the unit's next tick, or at once when now (with
   whatever else of the unit is ready, as the engine's own start runs it); argc words in args;
   callback, if any, gets the thread's result. 1: started. 0: the script has nothing for the name,
   and no answer is given.
   Query: answered before it returns, through io; 0: the script has nothing for the name.
   Tick: once a game tick, where the engine runs the unit's script. */
int UG UgHostCall(UgUnit *u, const char *name, int argc, const int *args, unsigned callback, int now);
int UG UgHostQuery(UgUnit *u, const char *name, int io[4]);
void UG UgHostTick(UgUnit *u);

/* For the player. News: a line to show now, 0 when there is none. Errors: the i-th, newest first. */
typedef struct UgError { char kind[32], text[480]; int count; double at; } UgError;
typedef struct UgTime { double msPerTick; int kinds, units, threads; size_t memory; } UgTime;
int UG UgHostNews(char *line, size_t size);
int UG UgHostErrors(int i, UgError *e);
void UG UgHostTime(UgTime *t);

#ifdef __cplusplus
}
#endif
#endif
