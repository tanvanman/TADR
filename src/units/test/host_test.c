/* The unit-script host without the game: a made-up game with units of a few pieces, which asks of
   the scripts of a folder what the engine asks, and checks each answer. host_test.py builds and
   runs it.
     host_test.exe <folder> */
#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <float.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../host.h"

enum { PIECES = 8, DEGREE = 65536 / 360, BOS = 163840 };

typedef struct Fake
{
	int count, health, buildLeft;
	int angle[PIECES][3], target[PIECES][3], speed[PIECES][3], turning[PIECES][3], spin[PIECES][3];
	int offset[PIECES][3], goal[PIECES][3], rate[PIECES][3], moving[PIECES][3];
	int flags[PIECES];
	int rested, exploded, explodeFlags, emitted, emitType;
	UgUnit *script;
} Fake;

static char s_folder[600];
static char s_variant[8];                       /* tank.lua's edit to read: "", ".2" ... */
static char s_log[1 << 16];
static int s_tick, s_failed, s_checks;
static unsigned s_answered[16];
static int s_answers[16], s_answerCount;
static Fake *s_doomed;                          /* destroyed by its own script's next effect */

static void UG LogLine(const char *line)
{
	if (strlen(s_log) + strlen(line) + 2 < sizeof s_log) { strcat(s_log, line); strcat(s_log, "\n"); }
	printf("    %s\n", line);
}
static void *UG Read(const char *path, size_t *size)
{
	char full[800];
	FILE *f;
	void *data;
	long n;
	sprintf(full, "%s/%s%s", s_folder, path + strlen("scripts/"), !strcmp(path, "scripts/tank.lua") ? s_variant : "");
	f = fopen(full, "rb");
	if (!f) return NULL;
	fseek(f, 0, SEEK_END);
	n = ftell(f);
	fseek(f, 0, SEEK_SET);
	data = malloc(n + 1);
	*size = fread(data, 1, n, f);
	fclose(f);
	return data;
}
static void UG Release(void *data) { free(data); }
static double UG GameTime(void) { return s_tick / 30.0; }
static int UG Random(int n) { static unsigned seed = 7; seed = seed * 1103515245u + 12345u; return n > 0 ? (int)((seed >> 8) % (unsigned)n) : 0; }

static int UG HasPiece(void *unit, int piece) { return piece >= 0 && piece < ((Fake *)unit)->count; }
static void UG Turn(void *unit, int piece, int axis, int angle, int speed, int now)
{
	Fake *f = (Fake *)unit;
	f->spin[piece][axis] = 0;
	if (now || !speed) { f->angle[piece][axis] = angle; f->turning[piece][axis] = 0; return; }
	f->target[piece][axis] = angle;
	f->speed[piece][axis] = speed;
	f->turning[piece][axis] = 1;
}
static void UG Move(void *unit, int piece, int axis, int distance, int speed, int now)
{
	Fake *f = (Fake *)unit;
	if (now || !speed) { f->offset[piece][axis] = distance; f->moving[piece][axis] = 0; return; }
	f->goal[piece][axis] = distance;
	f->rate[piece][axis] = speed;
	f->moving[piece][axis] = 1;
}
static void UG Spin(void *unit, int piece, int axis, int speed, int acceleration)
{
	Fake *f = (Fake *)unit;
	(void)acceleration;
	f->spin[piece][axis] = speed;
	f->turning[piece][axis] = 0;
}
static void UG StopSpin(void *unit, int piece, int axis, int deceleration) { (void)deceleration; ((Fake *)unit)->spin[piece][axis] = 0; }
static void UG SetFlag(void *unit, int piece, int flag, int on)
{
	Fake *f = (Fake *)unit;
	f->flags[piece] = on ? f->flags[piece] | flag : f->flags[piece] & ~flag;
}
static int UG Angle(void *unit, int piece, int axis) { return ((Fake *)unit)->angle[piece][axis]; }
static int UG Offset(void *unit, int piece, int axis) { return ((Fake *)unit)->offset[piece][axis]; }
static int UG Turning(void *unit, int piece, int axis) { return ((Fake *)unit)->turning[piece][axis]; }
static int UG Moving(void *unit, int piece, int axis) { return ((Fake *)unit)->moving[piece][axis]; }
static void UG Rest(void *unit)
{
	Fake *f = (Fake *)unit;
	int i;
	memset(f->angle, 0, sizeof f->angle); memset(f->turning, 0, sizeof f->turning); memset(f->spin, 0, sizeof f->spin);
	memset(f->offset, 0, sizeof f->offset); memset(f->moving, 0, sizeof f->moving);
	for (i = 0; i < PIECES; i++) f->flags[i] = UG_SHOWN | UG_SHADED;
	f->rested++;
}
static void UG Step(void *unit)
{
	Fake *f = (Fake *)unit;
	int p, a;
	for (p = 0; p < f->count; p++)
		for (a = 0; a < 3; a++)
		{
			if (f->turning[p][a])
			{
				const int left = (short)(f->target[p][a] - f->angle[p][a]), by = f->speed[p][a] / 30;
				if (abs(left) <= by) { f->angle[p][a] = f->target[p][a]; f->turning[p][a] = 0; }
				else f->angle[p][a] += left < 0 ? -by : by;
			}
			f->angle[p][a] += f->spin[p][a] / 30;
			if (f->moving[p][a])
			{
				const int left = f->goal[p][a] - f->offset[p][a], by = f->rate[p][a] / 30;
				if (abs(left) <= by) { f->offset[p][a] = f->goal[p][a]; f->moving[p][a] = 0; }
				else f->offset[p][a] += left < 0 ? -by : by;
			}
		}
}
static int UG PiecePosition(void *unit, int piece, double xyz[3])
{
	(void)unit;
	xyz[0] = 100 + piece; xyz[1] = 200; xyz[2] = 300;
	return 1;
}
static void Doom(void)
{
	if (s_doomed)
	{
		Fake *f = s_doomed;
		s_doomed = NULL;
		UgHostDestroy(f->script);
		f->script = NULL;
	}
}
static void UG Explode(void *unit, int piece, int flags)
{
	Fake *f = (Fake *)unit;
	(void)piece;
	f->exploded++;
	f->explodeFlags = flags;
}
static void UG Emit(void *unit, int piece, int type)
{
	Fake *f = (Fake *)unit;
	(void)piece;
	f->emitted++;
	f->emitType = type;
	Doom();
}
static int UG Value(void *unit, int id)
{
	const Fake *f = (const Fake *)unit;
	return id == 4 ? f->health : id == 17 ? f->buildLeft : 0;
}
static void UG Answer(void *unit, unsigned callback, int value)
{
	(void)unit;
	if (s_answerCount < 16) { s_answered[s_answerCount] = callback; s_answers[s_answerCount++] = value; }
}

static const UgGame GAME = { LogLine, Read, Release, GameTime, Random, HasPiece, Turn, Move, Spin, StopSpin, SetFlag, Angle, Offset,
                             Turning, Moving, Rest, Step, PiecePosition, Explode, Emit, Value, Answer };

/* ---------------------------------------------------------------------------------- the checks */

static void Check(int good, const char *format, ...)
{
	char what[400];
	va_list args;
	va_start(args, format);
	_vsnprintf(what, sizeof what - 1, format, args);
	va_end(args);
	what[sizeof what - 1] = 0;
	s_checks++;
	if (!good) s_failed++;
	printf("%s %s\n", good ? "ok  " : "FAIL", what);
	fflush(stdout);
}

static int Logged(const char *text) { return strstr(s_log, text) != NULL; }
static void Forget(void) { s_log[0] = 0; s_answerCount = 0; }

/* The newest error whose text has `text`; its count, or 0. */
static int Error(const char *kind, const char *text)
{
	UgError e;
	int i;
	for (i = 0; UgHostErrors(i, &e); i++)
		if (!strcmp(e.kind, kind) && strstr(e.text, text)) return e.count;
	return 0;
}

static Fake *s_units[32];
static int s_unitCount;

static Fake *Make(int kind, int pieces, int id)
{
	Fake *f = (Fake *)calloc(1, sizeof *f);
	f->count = pieces;
	f->health = 60;
	Rest(f);
	f->rested = 0;
	f->script = UgHostCreate(kind, f, id);
	if (f->script) s_units[s_unitCount++] = f;
	return f;
}

static void Ticks(int n)
{
	int i, k;
	for (i = 0; i < n; i++)
	{
		s_tick++;
		for (k = 0; k < s_unitCount; k++)
			if (s_units[k]->script) UgHostTick(s_units[k]->script);
	}
}

static int Call(Fake *f, const char *name, int a0, int a1, unsigned callback, int now)
{
	const int args[2] = { a0, a1 };
	return UgHostCall(f->script, name, 2, args, callback, now);
}

static int Query(Fake *f, const char *name, int in, int *out1)
{
	int io[4] = { 0, 0, 0, 0 }, had;
	io[0] = in;
	io[1] = -7;
	had = UgHostQuery(f->script, name, io);
	if (out1) *out1 = io[1];
	return had ? io[0] : -1;
}

/* The answer given to a callback since Forget; -1: none. */
static int Answered(unsigned callback)
{
	int i;
	for (i = 0; i < s_answerCount; i++)
		if (s_answered[i] == callback) return s_answers[i];
	return -1;
}

static int Kind(const char *name, int count)
{
	static const char *const tank[] = { "base", "turret", "barrel", "flare1", "flare2" };
	static const char *const timed[] = { "a", "b", "c", "d", "p1", "p2", "p3" };
	static const char *const cob[] = { "base", "flare" };
	static const char *const doc[] = { "turret", "gun", "flare" };
	return UgHostLoadKind(name, !strcmp(name, "timed") ? timed : !strcmp(name, "cobnames") ? cob : !strcmp(name, "docexample") ? doc : tank, count);
}

/* ---------------------------------------------------------------------------------- the cases */

static void Tank(void)
{
	const int kind = Kind("tank", 5);
	Fake *a, *b;
	int wreck = 0;
	Check(kind > 0 && UgHostKindRuns(kind), "tank: the file loads");
	a = Make(kind, 5, 11);
	b = Make(kind, 5, 12);
	Check(a->script && b->script, "tank: two units");
	Call(a, "Create", 0, 0, 0, 1);
	Call(b, "Create", 0, 0, 0, 1);
	Check(!(a->flags[3] & UG_SHOWN) && !(a->flags[4] & UG_SHOWN) && (a->flags[0] & UG_SHOWN), "tank: Create hid the flares at once");
	Ticks(31);
	Forget();
	Call(a, "Activate", 0, 0, 0, 1);
	Check(Logged("report 11 tank 1 0 1 7 "), "tank: a thread slept a second and got its argument");

	/* aim: 90 degrees at 90 a second is 30 ticks, and the answer comes after */
	Forget();
	Check(Call(a, "AimPrimary", 16384, 65536 - 1820, 0xA1, 0) == 1, "tank: Aim starts");
	Check(Answered(0xA1) == -1 && !a->turning[1][1], "tank: Aim has not run before the unit's tick");
	Ticks(15);
	Check(a->turning[1][1] && a->angle[1][1] > 7000 && a->angle[1][1] < 9000 && Answered(0xA1) == -1, "tank: half way after half a second");
	Ticks(19);          /* 546 a tick: 31 ticks, then a tick for each of the two waits */
	Check(a->angle[1][1] == 16384 && a->angle[2][0] == 1820, "tank: the turret is on its heading and the barrel on its pitch, to the unit (%d, %d)", a->angle[1][1], a->angle[2][0]);
	Check(Answered(0xA1) == 1, "tank: Aim answered that it is on target");
	Check(!b->angle[1][1], "tank: the other unit did not move");

	/* a second aim ends the first, which never answers */
	Forget();
	Call(a, "AimPrimary", 0, 0, 0xA2, 0);
	Ticks(3);
	Call(a, "AimPrimary", 16384, 0, 0xA3, 0);
	Ticks(40);
	Check(Answered(0xA2) == -1 && Answered(0xA3) == 1, "tank: Restart ended the older aim, and only the newer answered");

	Check(Query(a, "AimFromPrimary", -1, NULL) == 1, "tank: the aim is measured from the entry's turret");
	Check(Query(a, "QueryPrimary", 0, NULL) == 3, "tank: the first shot leaves from the first flare");
	Call(a, "FirePrimary", 0, 0, 0, 0);
	Ticks(1);
	Check((a->flags[3] & UG_SHOWN) && a->offset[2][2] < 0, "tank: Fire showed the flare and kicked the barrel");
	Ticks(5);
	Check(!(a->flags[3] & UG_SHOWN), "tank: the flare is hidden after 0.15 s");
	Check(a->offset[2][2] > -(int)(2.4 * BOS) - 2 && a->offset[2][2] < 0, "tank: the barrel is on its way back");
	Ticks(40);
	Check(a->offset[2][2] == 0, "tank: the barrel is back");
	Check(Query(a, "QueryPrimary", 0, NULL) == 4, "tank: the second shot leaves from the second flare");
	Check(Query(a, "SweetSpot", 0, NULL) == 0, "tank: SweetSpot is the base");
	Check(Query(a, "QuerySecondary", 5, NULL) == -1, "tank: nothing for a weapon the script does not describe");

	Call(a, "RockUnit", 0, -800, 0, 0);
	Call(a, "HitByWeapon", 0, 400, 0, 0);
	Call(a, "TargetCleared", 0, 0, 0, 0);
	Call(a, "SetMaxReloadTime", 1500, 0, 0, 0);
	Ticks(1);
	Forget();
	Call(a, "Activate", 0, 0, 0, 1);
	Check(Logged(" 1 90 90 90 0 nil 1.5 -22"), "tank: TargetCleared, Rock, HitByWeapon and SetMaxReloadTime got the weapon, the directions, the tilts and the seconds");
	Check(Logged("report 11 tank 1 1 "), "tank: one shot counted");

	Check(Query(a, "Killed", 20, &wreck) == 20 && wreck == 1, "tank: Killed lightly leaves the first wreck");
	Check(a->exploded == 2 && a->explodeFlags == 32, "tank: Killed threw two pieces (%d, %d)", a->exploded, a->explodeFlags);
	Query(a, "Killed", 40, &wreck);
	Check(wreck == 2, "tank: Killed harder leaves the second");
	Query(a, "Killed", 100, &wreck);
	Check(wreck == 0, "tank: Killed outright leaves none");
	Check(Call(a, "Nonsense", 0, 0, 0xA4, 0) == 0 && Query(a, "Nonsense", 0, NULL) == -1, "tank: a name the host does not know is refused");

	/* the file is edited: without Reload, every unit starts again */
	strcpy(s_variant, ".2");
	Forget();
	Check(UgHostReloadKind(kind) == 1, "reload: the edited file is taken");
	Check(a->rested == 1 && b->rested == 1 && a->angle[1][1] == 45 * 65536 / 360, "reload: the pieces went to rest and Create ran again (%d)", a->angle[1][1]);
	Call(a, "Activate", 0, 0, 0, 1);
	Check(Logged("report2 11 true nil nil"), "reload: the unit's table was emptied");
	Ticks(40);
	Forget();
	Call(a, "Activate", 0, 0, 0, 1);
	Check(Logged("report2 11 true nil nil"), "reload: the old threads are gone");

	/* an edit with a mistake: the units keep what they had */
	strcpy(s_variant, ".3");
	Forget();
	Check(UgHostReloadKind(kind) == 0 && UgHostKindRuns(kind), "reload: a file that does not compile is refused");
	Check(Error("tank", "scripts/tank.lua:4:") > 0, "reload: the error names the file and the line");
	Call(a, "Activate", 0, 0, 0, 1);
	Check(Logged("report2 11 true"), "reload: the units go on with the script they had");

	/* an edit with Reload: the units carry on */
	strcpy(s_variant, ".4");
	Forget();
	Check(UgHostReloadKind(kind) == 1 && a->rested == 1, "reload: with Reload the pieces stay as they were");
	Call(a, "Activate", 0, 0, 0, 1);
	Check(Logged("report4 11 true kept 1"), "reload: Reload got each unit with what it kept");
	s_variant[0] = 0;
}

static void CobNames(void)
{
	const int kind = Kind("cobnames", 2);
	Fake *a = Make(kind, 2, 21);
	Forget();
	Call(a, "AimPrimary", 8192, 0, 0xB1, 0);
	Call(a, "AimSecondary", 8192, 0, 0xB2, 0);
	Call(a, "FirePrimary", 0, 0, 0, 0);
	Ticks(1);
	Check(Answered(0xB1) == 1 && Answered(0xB2) == 0, "cob names: AimPrimary's 1 is on target, AimSecondary's 0 is not");
	Check(Query(a, "QueryPrimary", 0, NULL) == 1 && Query(a, "AimFromPrimary", -1, NULL) == 0, "cob names: QueryPrimary and AimFromPrimary give their pieces");
	Call(a, "Activate", 0, 0, 0, 1);
	Check(Logged("cob 45 true"), "cob names: the heading came in degrees, and FirePrimary ran");
	Check(Call(a, "AimTertiary", 0, 0, 0xB3, 0) == 0, "cob names: nothing for a callback the script lacks");
}

static void Timed(void)
{
	const int kind = Kind("timed", 7);
	Fake *a = Make(kind, 7, 31);
	const int start = s_tick;
	double aDone = 0, bDone = 0, cDone = 0;
	const char *line;
	Call(a, "Create", 0, 0, 0, 1);
	Check(a->angle[6][1] == 30 * 65536 / 360, "timed: a turn without a speed is at once");
	Ticks(5);
	Check(abs(a->angle[0][1] - 16384 / 3) < 3, "timed: a third of the turn after a third of the time (%d)", a->angle[0][1]);
	Ticks(10);
	Check(a->angle[0][1] == 16384, "timed: on the target exactly at its time");
	Check(a->offset[1][0] == 6 * BOS, "timed: half way, an eased move is half way (%d)", a->offset[1][0]);
	Ticks(15);
	Check(a->offset[1][0] == 12 * BOS, "timed: the move arrives exactly");
	Check(abs((short)a->angle[2][0] + 10 * 65536 / 360) < 3, "timed: the script's own curve is followed (%d)", (short)a->angle[2][0]);
	Check((a->angle[3][2] & 0xFFFF) == 350 * 65536 / 360 && a->angle[4][1] > 0 && a->angle[5][1] < 0, "timed: a turn goes the short way, and spins spin");
	Ticks(60);
	Check((short)a->angle[2][0] == -(40 * 65536 / 360), "timed: the curve ends on the target (%d)", (short)a->angle[2][0]);
	Forget();
	Call(a, "Activate", 0, 0, 0, 1);
	line = strstr(s_log, "timed ");
	Check(line && sscanf(line, "timed %lf %lf %lf", &aDone, &bDone, &cDone) == 3, "timed: the waits ended");
	Check(aDone * 30 - start > 14 && aDone * 30 - start < 18, "timed: WaitTurn saw the timed turn end (%g ticks)", aDone * 30 - start);
	Check(bDone * 30 - start > 29 && bDone * 30 - start < 33, "timed: WaitMove saw the timed move end (%g ticks)", bDone * 30 - start);
	Check(cDone * 30 - start > 59 && cDone * 30 - start < 64, "timed: WaitUntil saw the last one end (%g ticks)", cDone * 30 - start);
	Check(Logged(" true false 30 false a -2.4 0"), "timed: WaitUntil's answers, PieceAngle, a piece's name, and PieceOffset in Move's unit");
	Check(!a->spin[4][1] && !a->spin[5][1], "timed: the spins were stopped");
}

static void Faulty(void)
{
	const int kind = Kind("faulty", 5);
	Fake *a = Make(kind, 5, 41);
	UgTime before, after;
	int wreck = 0, n;
	Call(a, "Create", 0, 0, 0, 1);
	Ticks(2);

	Forget();
	Call(a, "AimPrimary", 120 * DEGREE, 0, 0xC1, 0);
	Ticks(1);
	Check(Answered(0xC1) == 0 && Error("faulty", "attempt to index") == 1, "faulty: an error in Aim is an error, and not on target");
	Check(Error("faulty", "scripts/faulty.lua:13:") == 1 && Error("faulty", "in function") == 1, "faulty: with its file, line and where it came from");
	Call(a, "AimPrimary", 120 * DEGREE, 0, 0xC1, 0);
	Ticks(1);
	Check(Error("faulty", "attempt to index") == 2 && !strstr(strstr(s_log, "attempt to index") + 1, "attempt to index"), "faulty: the same error again is counted, not said again");

	Forget();
	Call(a, "AimPrimary", 60 * DEGREE, 0, 0xC2, 0);
	Ticks(1);
	Check(Answered(0xC2) == 0 && Error("faulty", "ran too long") == 1, "faulty: an endless loop is stopped");
	Call(a, "AimPrimary", 30 * DEGREE, 0, 0xC3, 0);
	Ticks(1);
	Check(Answered(0xC3) == 0 && Error("faulty", "ran too long") >= 1, "faulty: so is one that hides in pcall");

	UgHostTime(&before);
	Call(a, "AimPrimary", 15 * DEGREE, 0, 0xC4, 0);
	Ticks(1);
	UgHostTime(&after);
	Check(Answered(0xC4) == 0 && Error("faulty", "not enough memory") == 1, "faulty: one that eats the memory is stopped");
	Check(after.memory < before.memory + (4u << 20), "faulty: and what it took is given back (%u KB, was %u KB)", (unsigned)(after.memory >> 10), (unsigned)(before.memory >> 10));

	Call(a, "AimPrimary", 5 * DEGREE, 0, 0xC5, 0);
	Ticks(1);
	Check(Answered(0xC5) == 1, "faulty: and Aim still works after all that");

	Check(Query(a, "QueryPrimary", 3, NULL) == 0 && Error("faulty", "must answer at once") == 1, "faulty: a query that sleeps gets the first piece");
	Check(Query(a, "AimFromPrimary", 3, NULL) == 0 && Error("faulty", "AimFrom must give a piece") == 1, "faulty: one that gives no piece too");
	Check(Query(a, "SweetSpot", 3, NULL) == 0 && Error("faulty", "no sweet spot") == 1, "faulty: and one that fails");
	Check(Query(a, "Killed", 50, &wreck) == 50 && wreck == 1 && Error("faulty", "Killed gives the wreck") == 1, "faulty: a Killed that gives nonsense leaves the first wreck");

	Call(a, "Deactivate", 0, 0, 0, 1);
	Call(a, "StartMoving", 0, 0, 0, 1);
	Call(a, "StopMoving", 0, 0, 0, 1);
	Check(Error("faulty", "an axis is") == 1 && Error("faulty", "not a finite number") == 1, "faulty: a bad axis and a number that is not one are errors");
	Call(a, "TargetCleared", 0, 0, 0, 0);
	Ticks(2);
	Check(Error("faulty", "not in a coroutine of your own") == 1, "faulty: a wait in a coroutine of the script's own is an error");
	Call(a, "RockUnit", 800, 0, 0, 0);
	Ticks(3);
	Check(Error("faulty", "an ease function only gives a number") == 1 && !a->angle[0][1], "faulty: an ease function cannot move pieces");
	Call(a, "HitByWeapon", 400, 0, 0, 0);
	Ticks(40);
	Check(Error("faulty", "an ease function must give a number") == 1 && a->angle[0][0] == 10 * 65536 / 360, "faulty: one that gives no number is dropped, and the move arrives (%d)", a->angle[0][0]);

	Call(a, "FirePrimary", 0, 0, 0, 0);
	Ticks(2);
	Forget();
	Call(a, "Activate", 0, 0, 0, 1);
	UgHostTime(&after);
	Check(sscanf(strstr(s_log, "faulty true ") ? strstr(s_log, "faulty true ") : "", "faulty true %d", &n) == 1 && n > 50 && n < 64,
	      "faulty: Start stops at 64 threads, and the unit lived through it all (%d started)", n);
	Check(Error("faulty", "64 threads") >= 1, "faulty: which is said");
	Check(after.threads >= 60, "faulty: %d threads run", after.threads);
	Call(a, "StopMoving", 0, 0, 0, 0);
	Check(Call(a, "StopMoving", 0, 0, 0, 0) == 0, "faulty: with every thread taken, a call of the game is not started");
}

/* What the reviews of the host found a script could do to the game: each is now an error of the script. */
static void Hostile(void)
{
	const int kind = Kind("hostile", 5);
	Fake *a = Make(kind, 5, 43);
	UgTime t;
	int alive = 0, other = 0, mid;
	const char *line;
	Check(UgHostKindRuns(kind), "hostile: the file loads");
	Call(a, "Create", 0, 0, 0, 1);
	Ticks(2);

	Forget();
	Call(a, "AimPrimary", 170 * DEGREE, 0, 0xD1, 0);
	Ticks(3);
	UgHostTime(&t);
	Check(strstr(s_log, "hostile gsub false") && Error("hostile", "cannot wait inside a function") == 0, "hostile: a sleep inside string.gsub's function is an error the script can catch");
	Check(Answered(0xD1) == -1 && t.threads >= 1, "hostile: and the thread that then stops itself is ended once, when it returns");

	Forget();
	Call(a, "AimPrimary", 150 * DEGREE, 0, 0xD2, 0);
	Ticks(3);
	Check(strstr(s_log, "hostile resume false") && strstr(s_log, "hostile resume2 false") && strstr(s_log, "run by the game"), "hostile: a script cannot resume a thread of the unit");
	Check(Answered(0xD2) == 1 && Error("hostile", "from outside the game") == 0, "hostile: and those threads run as the game left them");

	Forget();
	Call(a, "AimPrimary", 130 * DEGREE, 0, 0xD3, 0);
	Ticks(1);
	Check(Answered(0xD3) == 0 && Error("hostile", "ran too long") == 1, "hostile: an endless xpcall handler is stopped as any endless loop");
	Call(a, "AimPrimary", 110 * DEGREE, 0, 0xD4, 0);
	Ticks(1);
	Check(Answered(0xD4) == 0 && Error("hostile", "hostile.lua:39: scripts/hostile.lua:39:") == 1, "hostile: coroutines inside coroutines without end are stopped");
	Call(a, "AimPrimary", 90 * DEGREE, 0, 0xD5, 0);
	Ticks(1);
	Check(Answered(0xD5) == 0 && Error("hostile", "too deep") == 1, "hostile: and string.gsub inside its own function");

	Forget();
	Call(a, "AimPrimary", 70 * DEGREE, 0, 0xD6, 0);
	Ticks(1);
	Check(Answered(0xD6) == 0 && Error("hostile", "lines written in one call") == 1 && strstr(s_log, "hostile flood 200") && !strstr(s_log, "hostile flood 201"),
	      "hostile: a call writes 200 lines to the log and no more");
	Forget();
	Call(a, "AimPrimary", 50 * DEGREE, 0, 0xD7, 0);
	Ticks(1);
	Check(Answered(0xD7) == 1 && strstr(s_log, "hostile xpcall true 5") && strstr(s_log, "hostile xpcall false handled oops"), "hostile: xpcall works as it is meant");

	Forget();
	Call(a, "AimPrimary", 30 * DEGREE, 0, 0xD8, 0);
	Ticks(1);
	Check(Answered(0xD8) == 0 && Error("hostile", "hostile.lua:53: ran too long") == 1, "hostile: a pattern that backtracks without end is stopped as any endless loop");
	Forget();
	Call(a, "AimPrimary", 18 * DEGREE, 0, 0xD9, 0);
	Ticks(1);
	Check(Answered(0xD9) == 0 && Error("hostile", "ran too long") == 1, "hostile: in string.gsub too, and catching it does not help");
	Forget();
	Call(a, "AimPrimary", 13 * DEGREE, 0, 0xDB, 0);
	Ticks(1);
	Check(Answered(0xDB) == 0 && Error("hostile", "hostile.lua:55: ran too long") == 1, "hostile: in string.gmatch");
	Forget();
	Call(a, "AimPrimary", 8 * DEGREE, 0, 0xDC, 0);
	Ticks(1);
	Check(Answered(0xDC) == 0 && Error("hostile", "hostile.lua:56: ran too long") == 1, "hostile: and in string.match");
	Forget();
	Call(a, "AimPrimary", 1 * DEGREE, 0, 0xDA, 0);
	Ticks(1);
	Check(Answered(0xDA) == 1 && strstr(s_log, "hostile pattern 1 50000 50001") && strstr(s_log, "hostile pattern 12 ab 3 c 45 def"), "hostile: a pattern that ends is matched as before");

	Call(a, "FirePrimary", 0, 0, 0, 0);
	Ticks(1);
	Check(Query(a, "AimFromPrimary", 3, NULL) <= 0, "hostile: a weapon's entry with a function behind it is read without running it");

	Forget();
	Call(a, "Activate", 0, 0, 0, 1);
	line = strstr(s_log, "hostile: hostile ");
	Check(line && sscanf(line, "hostile: hostile %d %d", &alive, &other) == 2 && alive > 10 && other == 2 && strstr(line, " false"),
	      "hostile: the unit lived through it, its other thread ran once, and TA.Random was refused while the file loaded (%d, %d)", alive, other);
	UgHostTime(&t);
	Check(t.threads - 0 >= 2, "hostile: its threads are counted right (%d in all)", t.threads);

	Call(a, "RockUnit", 0, 0, 0, 0);
	Ticks(16);
	mid = a->offset[0][1];
	Ticks(16);
	Check(mid > -1000 * BOS && mid < 1000 * BOS && a->offset[0][1] == 7000 * BOS, "hostile: a timed move from one far end to the other goes the right way (%d at half)", mid / BOS);

	Forget();
	Call(a, "Deactivate", 0, 0, 0, 1);
	line = strstr(s_log, "hostile include false");
	Check(line && !strstr(line, "true") && strstr(line, "only files under scripts/") && sscanf(strstr(line, "depth"), "depth %d", &alive) == 1 && alive > 100 && alive < 8000,
	      "hostile: a device's name is not a file to include, and the coroutines were stopped %d deep", alive);
	{
		const int selfish = Kind("selfish", 5);
		Check(selfish > 0 && !UgHostKindRuns(selfish) && Error("selfish", "include one another") == 1, "hostile: a file that includes itself is refused");
	}
}

/* A script whose instructions are few and slow: the count does not see it, the clock does. */
static void Stall(void)
{
	const int kind = Kind("stall", 5);
	Fake *a = Make(kind, 5, 47), *b;
	DWORD began;
	Call(a, "Create", 0, 0, 0, 1);

	Forget();
	Call(a, "AimPrimary", 10 * DEGREE, 0, 0xE1, 0);
	Ticks(1);
	Check(Answered(0xE1) == 1 && Logged("stall sorted 9 5 3 1 8000000"), "stall: a small sort and a text of 8 MB are as before");
	Call(a, "AimPrimary", 90 * DEGREE, 0, 0xE2, 0);
	Ticks(1);
	Check(Answered(0xE2) == 0 && Error("stall", "not enough memory") == 1, "stall: one text over 8 MB is refused");
	Call(a, "AimPrimary", 50 * DEGREE, 0, 0xE3, 0);
	Ticks(1);
	Check(Answered(0xE3) == 0 && Error("stall", "stall.lua:13: ran too long") == 1, "stall: a sort of twenty thousand is counted, and is over the count");
	Check(UgHostKindRuns(kind), "stall: the script runs on after those");

	Forget();
	began = GetTickCount();
	Call(a, "AimPrimary", 130 * DEGREE, 0, 0xE4, 0);
	Ticks(1);
	began = GetTickCount() - began;
	Check(Answered(0xE4) == 0 && Error("stall", "ran too long") >= 1 && began >= 900 && began < 3000, "stall: megabytes reversed for ever are ended by the clock (%u ms)", (unsigned)began);
	Check(!UgHostKindRuns(kind) && Error("stall", "held the game for over a second") == 1, "stall: and the script is switched off");
	Forget();
	began = GetTickCount();
	Call(a, "AimPrimary", 130 * DEGREE, 0, 0xE5, 0);
	Ticks(3);
	Check(Answered(0xE5) == -1 && !Logged("stall") && GetTickCount() - began < 500, "stall: its units are asked nothing more, and their threads wait");
	b = Make(kind, 5, 48);
	Check(!b->script, "stall: no new unit gets it");
	Check(UgHostReloadKind(kind) == 1 && UgHostKindRuns(kind), "stall: loaded again, it runs");
	Forget();
	Call(a, "AimPrimary", 10 * DEGREE, 0, 0xE6, 0);
	Ticks(2);
	Check(Answered(0xE6) == 1 && Logged("stall sorted") && Logged("stall alive"), "stall: and its units answer again");
}

static void Meddler(void)
{
	const int kind = Kind("meddler", 5);
	Fake *a = Make(kind, 5, 51), *b = Make(kind, 5, 52);
	Call(a, "Create", 0, 0, 0, 1);
	Call(b, "Create", 0, 0, 0, 1);
	Forget();
	Call(b, "Activate", 0, 0, 0, 1);
	Check(Logged("meddler false nil nil nil false"), "meddler: no metatable, no other file's globals, no getfenv");
	Check((a->flags[0] & UG_SHOWN) && Error("meddler", "a script acts on its own unit") == 1, "meddler: a unit's call cannot move another unit");
}

static void Doomed(void)
{
	const int kind = Kind("doomed", 5);
	Fake *a = Make(kind, 5, 61);
	s_doomed = a;
	Call(a, "Activate", 0, 0, 0, 1);
	Check(!a->script && (a->flags[0] & UG_SHOWN) && Error("doomed", "this unit is gone") == 1, "doomed: a unit destroyed in its own call is not touched again");
	Ticks(2);
}

static void Broken(void)
{
	static const struct { const char *name, *why; } files[] = {
		{ "syntax", "scripts/syntax.lua:2:" }, { "nopiece", "has no piece \"wing\"" }, { "silent", "never called TA.UnitScript" },
		{ "twice", "once in a file" }, { "loadloop", "ran too long" } };
	int i;
	for (i = 0; i < 5; i++)
	{
		const int kind = Kind(files[i].name, 5);
		Check(kind > 0 && !UgHostKindRuns(kind) && Error(files[i].name, files[i].why) == 1, "broken: %s.lua is refused, for \"%s\"", files[i].name, files[i].why);
		Check(!UgHostCreate(kind, NULL, 1), "broken: and no unit of it runs a script");
	}
	Check(Kind("absent", 5) == 0, "broken: no file, no kind");
}

/* The first script of docs/lua-unit-scripts.md, which host_test.py cuts out of the page. */
static void DocExample(void)
{
	const int kind = Kind("docexample", 3);
	Fake *a;
	int wreck = 0;
	Check(kind > 0 && UgHostKindRuns(kind), "doc: the reference's first script loads");
	a = Make(kind, 3, 21);
	Call(a, "Create", 0, 0, 0, 1);
	Check(a->script && !(a->flags[2] & UG_SHOWN), "doc: Create hid the flare");
	Forget();
	Call(a, "AimPrimary", 16384, 0, 0xD1, 0);
	Ticks(40);
	Check(a->angle[0][1] == 16384 && Answered(0xD1) == 1, "doc: Aim turned the turret and answered (%d)", a->angle[0][1]);
	Check(Query(a, "AimFromPrimary", -1, NULL) == 0 && Query(a, "QueryPrimary", -1, NULL) == 2 && Query(a, "SweetSpot", -1, NULL) == 0, "doc: the three pieces asked for");
	Call(a, "FirePrimary", 0, 0, 0, 0);
	Ticks(1);
	Check((a->flags[2] & UG_SHOWN) && a->offset[1][2] < 0, "doc: Fire showed the flare and kicked the gun");
	Ticks(30);
	Check(!(a->flags[2] & UG_SHOWN) && a->offset[1][2] == 0, "doc: the flare is hidden and the gun is back (%d)", a->offset[1][2]);
	Ticks(200);
	Check(a->angle[0][1] == 0, "doc: the turret turned back after its five seconds (%d)", a->angle[0][1]);
	Query(a, "Killed", 20, &wreck);
	Check(wreck == 1, "doc: Killed lightly leaves the first wreck");
	Query(a, "Killed", 80, &wreck);
	Check(wreck == 2 && !Logged("docexample:"), "doc: Killed harder leaves the second, and the script made no error");
}

int main(int argc, char **argv)
{
	char line[300];
	UgTime t;
	unsigned cw;
	int news = 0;
	if (argc < 2) return 2;
	strcpy(s_folder, argv[1]);
	_controlfp(_PC_53 | _RC_NEAR, _MCW_PC | _MCW_RC);
	cw = _controlfp(0, 0);
	Check(UgHostStart(&GAME) && UgHostStarted(), "the host starts");
	Meddler();                                  /* first: what it spoils must be its own */
	Tank();
	CobNames();
	Timed();
	Faulty();
	Hostile();
	Stall();
	Doomed();
	Broken();
	DocExample();
	while (UgHostNews(line, sizeof line)) news++;
	Check(news > 0 && news <= 8, "the player is told of errors, a few at a time (%d)", news);
	UgHostTime(&t);
	printf("     %d kinds, %d units, %d threads, %u KB, %.4f ms a tick\n", t.kinds, t.units, t.threads, (unsigned)(t.memory >> 10), t.msPerTick);
	Check(t.kinds == 9 && t.units == 10, "the count of kinds and units (%d, %d)", t.kinds, t.units);
	Check(_controlfp(0, 0) == cw, "the processor's rounding is as the game left it");
	UgHostStop();
	UgHostTime(&t);
	Check(!UgHostStarted() && !t.memory && !t.units && !t.threads, "the host stops and gives everything back");
	Check(UgHostStart(&GAME) && Kind("tank", 5) > 0, "and starts again");
	UgHostStop();
	printf("%d checks, %d failed\n", s_checks, s_failed);
	return s_failed ? 1 : 0;
}
