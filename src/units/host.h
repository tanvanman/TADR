#ifndef UNITS_HOST_H
#define UNITS_HOST_H
/* Runs the units' Lua scripts: one Lua state for all of them, a table a unit, a coroutine a thread.
   Plain C that knows nothing of the game: what a script reads or changes goes through the UgGame
   functions the game fills in, every one of them, in the engine's own numbers. One thread at a time: the game's, and
   the loader's while a level loads. */
#include <stddef.h>
#include "../lua/facts.h"

#ifdef __cplusplus
extern "C" {
#endif

#define UG __cdecl

enum { UG_SHOWN = 1, UG_CACHED = 2, UG_SHADED = 4 };            /* a piece's flags */
enum { UG_THREADS = 64 };                                       /* of one unit */
enum { UG_WEAPONS = 16 };                                       /* a unit's weapon slots at most: the engine's three, and what the game adds */
enum { UG_TARGETS = 64 };                                       /* units a script is given to choose from, or told of as enemies */
enum { UG_JOBS = 32 };                                          /* units one unit builds on its pieces at once, and queued types a script is told of */
enum { UG_MESSAGE = 200, UG_BEGUN = 5 };                        /* what one unit sends at once, in bytes; what it says of a unit it begins (UgHostBegun) */
enum { UG_UNIT_IDS = 65536 };                                   /* a unit's number in the game is under it */

typedef LcOrder UgOrder;

/* Which units (facts.h): near and builtBy are units, and the player that asks is the unit's own. */
enum { UG_OWNER_ME = LC_OWNER_ME, UG_OWNER_ALLY = LC_OWNER_ALLY, UG_OWNER_ENEMY = LC_OWNER_ENEMY };
typedef LcFilter UgFilter;

/* A unit under construction on a piece of another: its number, the piece (-1: none it can tell),
   and the part still to build, 1 down to 0. A type the player queued, and how many. */
typedef struct UgJob { int id, piece; double left; } UgJob;
typedef struct UgQueued { char name[32]; int count; } UgQueued;
enum { UG_JOB_SPEED, UG_JOB_PAUSE };
enum { UG_FOLDERS = 4 };                                        /* how deep under scripts/ a file that is included can lie: the game's unit check looks no deeper */
/* What a mothership tells a drone of hers, or a script its own unit: a point is map pixels, x and z.
   UG_TASK_HALT: no task any more. UG_TASK_KEEP: an end to UG_TASK_RECLAIM. */
enum { UG_TASK_NONE, UG_TASK_GOTO, UG_TASK_ATTACK, UG_TASK_STRIKE, UG_TASK_GUARD, UG_TASK_PATROL, UG_TASK_HALT,
       UG_TASK_DOCK, UG_TASK_REPAIR, UG_TASK_RECLAIM, UG_TASK_KEEP };
enum { UG_PATROL = 16 };                                        /* points of a patrol at most */
typedef struct UgTask { int what, target, piece, count; double points[UG_PATROL][2]; } UgTask;
enum { UG_WHY = 160 };                                          /* room for the reason a call gives when it does nothing */

typedef struct UgGame
{
	void (UG *log)(const char *line);
	void *(UG *read)(const char *path, size_t *size);           /* scripts/NAME.lua and what it includes */
	void (UG *release)(void *data);
	int (UG *unitsOwn)(const char *path);                       /* scripts/NAME.lua is the script of a unit type of the game */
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
	int (UG *get)(void *unit, int id, int a, int b, int c, int d);  /* COB's GET */
	void (UG *set)(void *unit, int id, int value);              /* COB's SET */
	void (UG *answer)(void *unit, unsigned callback, int value); /* a start's result, to who asked the unit for it */

	/* Other units, by their numbers in the game. */
	int (UG *armed)(void *unit, int slot);                      /* whether the unit has a weapon in the slot, from 1 */
	int (UG *about)(void *unit);                                /* the unit its order is about; 0: none */
	int (UG *carrier)(int other);                               /* who carries it; 0: no one, or there is no such unit */
	int (UG *carried)(void *unit, int *others, int room);       /* the units it carries; how many of them */
	int (UG *attach)(void *unit, int other, int piece, char *why);  /* COB's attach-unit; piece -1: out of sight. 0: not made, and why */
	void (UG *drop)(void *unit, int other);                     /* COB's drop-unit */

	/* What a script is told of the game. A place is in map pixels, y its height; a heading in
	   degrees, 0 towards +z and 90 towards +x; a velocity in map pixels a second. */
	LcFacts facts;                                              /* the unit types (../lua/facts.h) */
	int (UG *mine)(void *unit);                                 /* its owner plays on this machine */
	/* The player of that number, from 1, and what it is to the unit's owner; 0: the owner itself. 0: there is none. */
	int (UG *player)(void *unit, int id, LcPlayer *out);
	/* Of the unit, or of another its owner sees (other: that one's number; 0: the unit itself). 0: there is none it sees. */
	int (UG *place)(void *unit, int other, double xyz[3], double *heading, double velocity[3]);
	int (UG *order)(void *unit, UgOrder *out);                  /* 0: it has none */
	int (UG *other)(void *unit, int id, LcUnit *out);           /* another unit, as the unit's owner sees it, or the unit itself (id 0); 0: none it sees */
	int (UG *getOf)(int other, int id, int *value);             /* COB's GET, of another unit; 0: it has no script */
	double (UG *waterLevel)(void);                              /* the height of the sea, in map pixels */
	/* Whether the unit numbered `host` carries `other`; then the piece it is on (-1: out of sight), and whether it is an aircraft. */
	int (UG *aboard)(int host, int other, int *piece, int *flies);
	/* The unit it carries on the piece, finished or not; built: only one that it built there itself. 0: none. */
	int (UG *onPiece)(void *unit, int piece, int built);
	/* Units by their numbers in the game. playerOf: the player of a unit that lives, 0 to 9 as this
	   machine counts them; -1: there is no such unit. passes: `other` lives and passes the filter of
	   `from`, seen or not. units: the numbers of those that do, of enemies those in sight alone, into
	   ids while there is room; how many there are. In the order of their numbers, or with `near_` the
	   nearest first. */
	int (UG *playerOf)(int id);
	int (UG *passes)(int from, int other, const UgFilter *f);
	int (UG *units)(int from, const UgFilter *f, int *ids, int room);
	/* A message for units with a COB script: the one numbered `to`, of the sender's player, or with 0
	   all that pass the filter. Starts Msg_NAME in each that has it, with up to four numbers. */
	void (UG *tell)(int from, int to, const UgFilter *f, const char *name, const int *values, int count);
	/* A message or a shared value of the unit, to the other machines of a network game, which hand
	   it to UgHostReceive. Nothing done where there are none. */
	void (UG *send)(void *unit, const unsigned char *bytes, int size);
	/* A unit's weapons, slot from 1.
	   weaponName: the weapon's name; 0: the slot has none.
	   weaponTarget: what the slot aims at: 0 nothing, 1 the unit *other, 2 the point xyz.
	   weaponReload: game ticks until it may fire, -1 without a weapon; stock: what its stockpile
	   holds, -1 for a weapon without one.
	   weaponCanHit: it may shoot at that unit, which its owner sees, and reaches it from here. With
	   xz (map pixels; NULL for a unit): the same of that point of the ground or the sea.
	   weaponPrefer: the unit, or the point xz, the script wants the slot to aim at while it can;
	   other 0 and no xz: none any more. 0: it cannot be hit now, and nothing is changed.
	   weaponClear: the slot has no target, and none that the script wanted. */
	int (UG *weaponName)(void *unit, int slot, char name[32]);
	int (UG *weaponTarget)(void *unit, int slot, int *other, double xyz[3]);
	int (UG *weaponReload)(void *unit, int slot, int *stock);
	int (UG *weaponCanHit)(void *unit, int slot, int other, const double *xz);
	int (UG *weaponPrefer)(void *unit, int slot, int other, const double *xz);
	void (UG *weaponClear)(void *unit, int slot);
	/* Building on the unit's pieces. why: UG_WHY bytes.
	   jobs: the units under construction on the unit's pieces now, as any machine sees them, into
	   out while there is room; how many there are.
	   built: `other` lives and is finished.
	   build: starts a unit of the type NAME on the piece: its number; 0 and why.
	   job: of the build of the unit `id`: UG_JOB_SPEED, the part of the unit's build speed it gets,
	   0 to 1; UG_JOB_PAUSE, value 1 or 0. 1: done; 0 and why.
	   queued: the types the player has queued with the unit, in order, into out while there is
	   room; how many there are.
	   setDown: a unit the unit carries, under its piece, or at xz (map pixels) when given. 1: it
	   stands there; 0 and why.
	   removeBuilt: a unit the unit built and carries leaves the game: one under construction as a
	   cancelled build does, a finished one with nothing given back. 1: done; 0 and why. */
	int (UG *jobs)(void *unit, UgJob *out, int room);
	int (UG *built)(int other);
	int (UG *build)(void *unit, const char *name, int piece, char *why);
	int (UG *job)(void *unit, int id, int what, double value, char *why);
	int (UG *queued)(void *unit, UgQueued *out, int room);
	int (UG *setDown)(void *unit, int other, const double *xz, char *why);
	int (UG *removeBuilt)(void *unit, int other, char *why);
	/* How the unit moves, where this machine decides for it.
	   layer: UG_LAYER_*: where it is.
	   limit: UG_LIMIT_SPEED and UG_LIMIT_TURN, a part of the unit file's top speed and turn rate, 0
	   to 1; UG_LIMIT_ALTITUDE, the height an aircraft flies at, in map pixels. A value below 0: as
	   the unit file has it. 1: done; 0 and why.
	   moves: UG_MOVE_GOTO, the unit goes to xz (map pixels) without an order of the player's;
	   UG_MOVE_HALT, it gives that up; UG_MOVE_LAND and UG_MOVE_TAKEOFF, for an aircraft. 1: done;
	   0 and why.
	   become: a unit of the type NAME takes the unit's place, with what it carries, builds and has
	   queued, and the unit leaves the game: the new unit's number; 0 and why. */
	int (UG *layer)(void *unit);
	int (UG *limit)(void *unit, int what, double value, char *why);
	int (UG *moves)(void *unit, int what, const double *xz, char *why);
	int (UG *become)(void *unit, const char *name, char *why);
	/* script.forms: the unit goes on as another unit's file, with the same model and the same script.
	   form: `kind`, the script of the type `name`, is from now on the script of the type `unit` too:
	   asked for each form as a file has been run, with UgHostHoldKind where that is new. 1: it is; 0 and why.
	   change: the unit is of the type `unit`, one of its forms, from the end of its turn, and comes to
	   its height, tilt and speed over that many seconds. 1: it will be; 0 and why. */
	int (UG *form)(int kind, const char *name, const char *unit, char *why);
	int (UG *change)(void *unit, const char *name, double seconds, char *why);
	/* The message of it, on every machine: the unit numbered `id`, which has that health and need not
	   have a script, has taken the place of the one numbered `old`, and what that one built is known
	   as built by it. */
	void (UG *became)(int id, int old, int health);
	/* On the other machines: the unit numbered `id` is one that unit `from` builds on a piece of its. */
	void (UG *begun)(int from, int id);
	/* Whether the game draws the health bar of the unit numbered `id`, on this machine: SHOWN 0
	   hides it. Drawing only. 1: done; 0 and why. */
	int (UG *healthBar)(int id, int shown, char *why);
	/* Drones: units built on a hardpoint that holds "drone", and told what to do by the script alone.
	   task: what the drone numbered `drone`, one of the unit's, does from now on; 0: the unit itself,
	   which attacks, guards or patrols. 1: done; 0 and why.
	   motherOf: the unit whose drone that one is; 0: it is no drone.
	   layerOf, orderOf: of another unit, as layer and order of the unit itself. */
	int (UG *task)(void *unit, int drone, const UgTask *t, char *why);
	int (UG *motherOf)(int other);
	int (UG *layerOf)(int other);
	int (UG *orderOf)(int other, UgOrder *out);
	int (UG *reserved)(void *unit, int piece);                  /* a drone is on its way to the piece */
} UgGame;

typedef struct UgUnit UgUnit;

int UG UgHostStart(const UgGame *game);                         /* 0: no memory for it */
void UG UgHostStop(void);                                       /* every kind and unit is forgotten */
int UG UgHostStarted(void);

/* A unit kind: scripts/NAME.lua, read here and run by UgHostRunKind. pieces: its pieces' names in the
   game's order. 0 when there is no such file; else the kind's number, for good: a file that fails as it
   is run is read again by UgHostReloadKind. */
int UG UgHostLoadKind(const char *name, const char *const *pieces, int count);
/* Runs a kind's file, the once: apart from the load, for a game that reads its unit types one after
   the other and has the facts of them all (Game.UnitInfo) only then. 1: units of it can be made. */
int UG UgHostRunKind(int kind);
int UG UgHostKindWaits(int from);                               /* the first kind from that number on whose file has not been run yet; 0: none */
int UG UgHostKindRuns(int kind);                                /* its file loaded: units of it can be made */
int UG UgHostKindAsks(int kind);                                /* UG_ASKS_*: what its script has of them */
const char *UG UgHostKindName(int kind);                        /* NULL: no kind has the number */
void UG UgHostHoldKind(int kind);                               /* one more unit type runs it */
int UG UgHostDropKind(int kind);                                /* one fewer; 1: it was the last, and the kind is gone with its units */
double UG UgHostFormSeconds(const UgUnit *u, const char *unit); /* how long the unit takes to change into its form of that type; -1: it has none */
/* Reads the file again. 1: the new one runs, and every unit of the kind has been started afresh, or
   passed to the script's Reloaded. 0: it failed, and the units go on as they were. */
int UG UgHostReloadKind(int kind);

/* id: the unit's number in the game. NULL: no memory, or the kind does not run. */
UgUnit *UG UgHostCreate(int kind, void *unit, int id);
void UG UgHostDestroy(UgUnit *u);

/* What the engine asks of a unit's script, by the name the engine has for it (COB's).
   Call: started as a thread, which first runs at the unit's next tick, or at once when now (with
   whatever else of the unit is ready, as the engine's own start runs it); argc words in args,
   which is the four words the engine writes whatever argc says (TransportDrop's second is where to
   set the unit down, with an argc of 1: 0x4069A3); callback, if any, gets the thread's result. 1: started. 0: the script has nothing for the name,
   and no answer is given.
   Query: answered before it returns, through io; 0: the script has nothing for the name.
   Tick: once a game tick, where the engine runs the unit's script. */
int UG UgHostCall(UgUnit *u, const char *name, int argc, const int *args, unsigned callback, int now);
int UG UgHostQuery(UgUnit *u, const char *name, int io[4]);
void UG UgHostTick(UgUnit *u);

/* What the game asks a script about a weapon where it decides for the unit, answered before it
   returns. slot from 1.
   Asks: UG_ASKS_*, what the unit's script has of all that is asked here and below.
   CanFire: the weapon is loaded and aimed, and the game is about to fire it. 0 holds the shot; 1
   for a script without CanFire, or one that failed.
   Choose: the game is about to give the weapon a target, ids[0]; the other units it can hit follow,
   nearest first. The number of the unit the script takes; 0: none, the weapon gets no target now;
   -1: the game's own choice stands (a script without ChooseTarget, one that failed, an answer
   that is no unit of the list). */
enum { UG_ASKS_FIRE = 1, UG_ASKS_TARGET = 2, UG_ASKS_BUILD = 4, UG_ASKS_DONE = 8, UG_ASKS_HARD = 16, UG_ASKS_PLACE = 32, UG_ASKS_STEER = 64, UG_ASKS_CALLIN = 128, UG_ASKS_AIM = 256 };
enum { UG_LAYER_GROUND = LC_LAYER_GROUND, UG_LAYER_AIR = LC_LAYER_AIR, UG_LAYER_CARRIED = LC_LAYER_CARRIED };
enum { UG_LIMIT_SPEED, UG_LIMIT_TURN, UG_LIMIT_ALTITUDE };
enum { UG_MOVE_GOTO, UG_MOVE_HALT, UG_MOVE_LAND, UG_MOVE_TAKEOFF };

/* What the game asks a script that steers (UG_ASKS_STEER: it has Steer), each tick its unit moves
   along a path, on the machine that decides for it. goal: the next point of the path in map
   pixels, whether it is the path's last, and the heading (degrees, 0 towards +z) and the
   speed (map pixels a second) the game would take. Gives UG_STEERS_HEADING and UG_STEERS_SPEED for
   what the script answered, into heading and speed; 0: the game's own. */
typedef struct UgGoal { double x, z; int last; double heading, speed; } UgGoal;
enum { UG_STEERS_HEADING = 1, UG_STEERS_SPEED = 2 };
int UG UgHostSteer(UgUnit *u, const UgGoal *goal, double *heading, double *speed);

/* A piece of a type's model by its name, capitals or not (-1: it has none; -2: no script of the type
   runs), and the name of a unit's piece (NULL: no such piece): for what passes from one unit to the
   unit that takes its place. */
int UG UgHostTypePiece(const char *type, const char *name);
const char *UG UgHostPieceName(const UgUnit *u, int piece);
int UG UgHostAsks(const UgUnit *u);
int UG UgHostCanFire(UgUnit *u, int slot);
int UG UgHostChoose(UgUnit *u, int slot, const int *ids, int count);

/* What the game asks a script with pads that calls aircraft in (UG_ASKS_CALLIN: it has CanCallIn),
   answered before it returns: 1 when the unit OTHER, a damaged aircraft of its player with nothing
   to do, is to come and land on it. 0: not that one, also for a script that failed. */
int UG UgHostCallIn(UgUnit *u, int other);

/* Hardpoints: the pieces a script names in script.hardpoints, each with what it holds and the unit
   types it takes (none named: any).
     UG_HOLDS_BUILD      what is built there is let go: a plant's (UG_ASKS_DONE: the script has
                         UnitFinished, and lets it go itself)
     UG_HOLDS_EXTENSION  what is built there stays, and fights as the unit is told to (UG_ASKS_HARD:
                         the script has such hardpoints)
     UG_HOLDS_DRONE      what is built there is a drone
     UG_HOLDS_AIRCRAFT   a pad for aircraft
     UG_HOLDS_PASSENGER  a place for a unit that is carried
   UG_ASKS_BUILD: units are built on some of them. UG_ASKS_PLACE: the script has ChooseHardpoint.
   Holds: UG_HOLDS_* of the piece.
   Takes: 1 when a hardpoint that units are built on takes the type NAME.
   Hardpoint: the piece a unit of the type is to be built on: script:ChooseHardpoint's, or the first
   free one that takes it. -1: none now.
   Targetable: 1 when the unit numbered `on` is hit and hurt by itself on that piece.
   Fights: 1 when what is on the piece shoots while it is there. */
enum { UG_HARDPOINTS = 32, UG_ACCEPTS = 16, UG_FORMS = 16 };
enum { UG_HOLDS_NOTHING, UG_HOLDS_BUILD, UG_HOLDS_EXTENSION, UG_HOLDS_DRONE, UG_HOLDS_AIRCRAFT, UG_HOLDS_PASSENGER };
int UG UgHostHolds(const UgUnit *u, int piece);
int UG UgHostTakes(const UgUnit *u, const char *name);
int UG UgHostHardpoint(UgUnit *u, const char *name);
int UG UgHostTargetable(const UgUnit *u, int piece, int on);
int UG UgHostFights(const UgUnit *u, int piece);
/* The piece of the script's hardpoint h, from 0, in the order of the model's pieces; -1: past the last. */
int UG UgHostHardpointPiece(const UgUnit *u, int h);

/* Drones (UgGame's task), by the settings of the hardpoints that take their type.
   DroneType: 1 when a hardpoint of the unit's script holds drones of the type.
   DroneRange: how far from the unit they go, in map pixels; -1: as far as the drone's own weapon reaches.
   DronesStay: 1 when they live on without the unit, as units of the player's.
   Repairs: UG_REPAIRS_* of the piece, for a drone of the type NAME (NULL: any).
   Drone: tells the script what became of a drone, started as a call of the game is; name: its type. */
enum { UG_REPAIRS_DRONES = 1, UG_REPAIRS_AIRCRAFT = 2 };
enum { UG_DRONE_IDLE, UG_DRONE_LOST, UG_DRONE_REPAIRED };
int UG UgHostDroneType(const UgUnit *u, const char *name);
int UG UgHostDroneRange(const UgUnit *u, const char *name);
int UG UgHostDronesStay(const UgUnit *u, const char *name);
int UG UgHostRepairs(const UgUnit *u, int piece, const char *name);
void UG UgHostDrone(UgUnit *u, int what, int drone, int piece, const char *name);

/* A menu for the unit, drawn by the game's HUD: the values its script has set with self:SetMenu, in
   the order they were first set, and what the player did there, which script:Message is told, from the player.
   MenuValue: the i-th from 0; 0: past the last. */
enum { UG_MENU = 64, UG_MENU_TEXT = 32 };
enum { UG_MENU_FALSE, UG_MENU_TRUE, UG_MENU_NUMBER, UG_MENU_WORD };
typedef struct UgMenuValue { char name[UG_MENU_TEXT]; int is; double number; char text[UG_MENU_TEXT + 1]; } UgMenuValue;
int UG UgHostMenuValue(const UgUnit *u, int i, UgMenuValue *out);
/* What the unit `id` is to the one it is on or belongs to ("drone"), and the name of the hardpoint it
   is on; NULL: nothing. own: it is of the player that asks. */
const char *UG UgHostRole(int id, int own, char hardpoint[32]);
/* What the units of a player, from 1, share under the name; 0: nothing, or a value no menu could hold. */
int UG UgHostShared(int player, const char *name, UgMenuValue *out);
int UG UgHostMenuPress(UgUnit *u, const UgMenuValue *pressed);  /* 1: the script has a Message, which is called */

/* What a unit of another machine sent (UgGame's send), once the game knows that machine decides for
   the unit UgHostSender names: 0 for bytes too short to name one. Bytes that are not whole do nothing. */
void UG UgHostReceive(const unsigned char *bytes, size_t size);
int UG UgHostSender(const unsigned char *bytes, size_t size);
/* What tells the other machines that the unit builds the unit numbered `id` on a piece of its, for
   the game to send: its size. */
int UG UgHostBegun(const UgUnit *u, int id, unsigned char out[UG_BEGUN]);
/* Of two messages of one player's units: both set the same shared value, so the later alone counts. */
int UG UgHostReplaces(const unsigned char *later, size_t laterSize, const unsigned char *earlier, size_t earlierSize);
/* A saved game. Keep: the unit's table as bytes, the host's until its next call; NULL when there is
   nothing to keep, or it is over 256 KB, which is said. Restore: at a load, after the unit was
   created again and its Create started: what the bytes hold is put back into the unit's table, over
   what Create set, and script:Loaded runs at the unit's next tick, before its threads. from NULL: a
   save without the table; Loaded runs all the same. Bytes that are not whole put nothing back. */
const void *UG UgHostKeep(UgUnit *u, size_t *size);
void UG UgHostRestore(UgUnit *u, const void *from, size_t size);
/* The same for what a player's units share (self:SetShared), by the player's index from 0: apart from
   any unit, since the player may have none with a script as the game is saved. NULL: nothing is shared. */
const void *UG UgHostKeepShared(int player, size_t *size);
void UG UgHostRestoreShared(int player, const void *from, size_t size);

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
