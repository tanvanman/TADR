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
	int id, about, values[32];
	const char *name;                           /* its type */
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
static int UG UnitsOwn(const char *path) { return !strcmp(path, "scripts/tank.lua"); }
static double UG GameTime(void) { return s_tick / 30.0; }
static int UG Random(int n) { static unsigned seed = 7; seed = seed * 1103515245u + 12345u; return n > 0 ? (int)((seed >> 8) % (unsigned)n) : 0; }

static int UG HasPiece(void *unit, int piece) { return piece >= 0 && piece < ((Fake *)unit)->count; }
static int s_slowTurn;                   /* a turn takes the game over a second: the clock's only test */
static void UG Turn(void *unit, int piece, int axis, int angle, int speed, int now)
{
	Fake *f = (Fake *)unit;
	if (s_slowTurn) Sleep(1100);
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
/* COB's twenty values: 7 answers with its operand, the rest are what was set. */
static int UG Get(void *unit, int id, int a, int b, int c, int d)
{
	const Fake *f = (const Fake *)unit;
	(void)c; (void)d;
	if (id == 4) return f->health;
	if (id == 17) return f->buildLeft;
	if (id == 7) return a * 1000;
	if (id == 14) return a == 0 && b > 0 ? 0 : 16384;
	if (id == 16) return ((a >> 16) + (a & 0xFFFF)) << 16;
	return id >= 1 && id <= 20 ? f->values[id] : 0;
}

/* The engine's SET starts Activate or Deactivate when the switch changes (0x48B090), from inside the script's own call. */
static int s_noActivate;                    /* as on another machine than the owner's: SET starts nothing */
static int s_nowActivate, s_inSet;          /* the first SET runs it at once, as a Create inside self:Build would run */
static int s_nowDeep;                       /* and every SET inside that one too */
static void UG Set(void *unit, int id, int value)
{
	Fake *f = (Fake *)unit;
	if (id < 1 || id > 20) return;
	if (id == 1 && f->values[1] != value)
	{
		f->values[1] = value;
		if (!s_noActivate)
		{
			const int now = s_nowActivate && (!s_inSet || s_nowDeep);
			s_inSet++;
			UgHostCall(f->script, value ? "Activate" : "Deactivate", 0, NULL, 0, now);
			s_inSet--;
		}
		return;
	}
	f->values[id] = value;
}

/* The units of the map by their numbers, for what one unit asks of the others: its player (0:
   there is no such unit), its type, its category and how far along the map it stands; whether
   others see it, and whether its script is COB's. */
enum { MAP_UNITS = 128 };
static int s_player[MAP_UNITS], s_along[MAP_UNITS], s_seen[MAP_UNITS], s_cob[MAP_UNITS];
static const char *s_type[MAP_UNITS], *s_category[MAP_UNITS];
static int UG PlayerOf(int id) { return id > 0 && id < MAP_UNITS ? s_player[id] - 1 : -1; }

static int s_carrier[64];                       /* by a unit's number: who carries it */
static int s_attachedAt[64];
static int s_unarmed;                    /* a slot the units have no weapon in; 0: all three are armed */
static int s_weapons = 3;                /* how many weapons the units have */
static int UG Armed(void *unit, int slot) { (void)unit; return slot != s_unarmed && slot <= s_weapons; }
static int UG About(void *unit) { return ((const Fake *)unit)->about; }
static int UG Carrier(int other) { return other > 0 && other < 64 ? s_carrier[other] : 0; }
static int UG Carried(void *unit, int *others, int room)
{
	int i, n = 0;
	for (i = 1; i < 64; i++)
		if (s_carrier[i] == ((const Fake *)unit)->id && n < room) others[n++] = i;
	return n;
}
static int s_blocked, s_refused;         /* the ground under a carried unit is not free; the game takes no unit */
static int UG Attach(void *unit, int other, int piece, char *why)
{
	if (other <= 0 || other >= 60) return 0;
	if (s_refused == 2) { strcpy(why, "a building is not carried"); return 0; }
	if (s_refused) return 1;
	s_carrier[other] = ((const Fake *)unit)->id;
	s_attachedAt[other] = piece;
	return 1;
}
static void UG Drop(void *unit, int other) { (void)unit; if (other > 0 && other < 64 && !s_blocked) s_carrier[other] = 0; }
static void UG Answer(void *unit, unsigned callback, int value)
{
	(void)unit;
	if (s_answerCount < 16) { s_answered[s_answerCount] = callback; s_answers[s_answerCount++] = value; }
}

/* What a script is told of the game: two unit types, two players; unit 9 is in sight, unit 10 is not. */
static int UG InfoOf(const char *name, LcUnitInfo *out)
{
	const int tank = !_stricmp(name, "reader"), plane = !_stricmp(name, "plane");
	if (!_stricmp(name, "tank")) { memset(out, 0, sizeof *out); strcpy(out->name, "tank"); out->mobile = 1; return 1; }
	if (!tank && !plane) return 0;
	memset(out, 0, sizeof *out);
	strcpy(out->name, tank ? "reader" : "plane");
	strcpy(out->title, tank ? "Reader" : "Plane");
	out->health = tank ? 900 : 200;
	out->metal = tank ? 150 : 80;
	out->flies = plane;
	out->mobile = 1;
	out->makes = -1;
	out->speed = tank ? 30 : 240;
	return 1;
}
static int UG InfoCount(void) { return 2; }
static int UG InfoAt(int i, LcUnitInfo *out) { return InfoOf(i ? "plane" : "reader", out); }
static int s_mine = 1;
static int UG Mine(void *unit) { (void)unit; return s_mine; }
/* What a player is to another: the players 1 and 4 are allies. */
static int OwnerBit(int me, int other) { return me == other ? UG_OWNER_ME : (me == 1 && other == 4) || (me == 4 && other == 1) ? UG_OWNER_ALLY : UG_OWNER_ENEMY; }
static int UG PlayerFacts(void *unit, int id, LcPlayer *out)
{
	static const char *const names[] = { "", "Cy", "Ada", "Bob", "Di" };
	const int mine = s_player[((const Fake *)unit)->id];
	int is;
	if (!id) id = mine;
	if (id < 1 || id > 4) return 0;
	is = OwnerBit(mine, id);
	out->id = id;
	strcpy(out->name, names[id]);
	strcpy(out->side, "ARM");
	out->relation = is == UG_OWNER_ME ? LC_ME : is == UG_OWNER_ALLY ? LC_ALLY : LC_ENEMY;
	out->color = 0x3050F0;
	out->alive = 1;
	out->seesEconomy = out->knowsRates = is != UG_OWNER_ENEMY;
	out->metal.stored = 400; out->metal.storage = 1000; out->metal.income = 12.5; out->metal.use = 3;
	return 1;
}
static int Yarded(int);
static int UG Place(void *unit, int other, double xyz[3], double *heading, double velocity[3])
{
	(void)unit;
	if (other && other != 9 && !Yarded(other)) return 0;
	xyz[0] = other ? 900 : 100; xyz[1] = other ? 5 : 20; xyz[2] = other ? 950 : 300;
	if (heading) *heading = 90;
	if (velocity) { velocity[0] = 30; velocity[1] = 0; velocity[2] = -15; }
	return 1;
}
static int s_ordered = 1;
static int UG Order(void *unit, UgOrder *out)
{
	(void)unit;
	if (!s_ordered) return 0;
	if (s_ordered == 3) { strcpy(out->kind, "STANDBY"); return 1; }
	strcpy(out->kind, "MOVE");
	out->unit = s_ordered == 2 ? 9 : 0;
	out->x = 640; out->y = 12; out->z = 480;
	return 1;
}
static int Yarded(int id);
static double DoneOf(int id);
static int UG Other(void *unit, int id, LcUnit *out)
{
	const Fake *f = (const Fake *)unit;
	const int own = !id;
	const char *type = "";
	if (own) id = f->id;
	if (Yarded(id)) type = id & 1 ? "PLANE" : "TANK";
	else if (own) type = s_type[id] ? s_type[id] : f->name;
	else if (id == 9) type = "plane";
	else if (id < MAP_UNITS && s_player[id] && s_type[id]) type = s_type[id];
	else return 0;
	out->id = id;
	out->player = s_player[id] ? s_player[id] : 3;
	strcpy(out->name, type);
	strcpy(out->title, id == 9 ? "Plane" : "A unit");
	out->progress = DoneOf(id);
	out->mine = s_player[id] == s_player[f->id];
	out->seesHealth = 1;
	out->health = id == 9 ? 150 : own ? f->health * 9 : 100;
	out->maxHealth = id == 9 ? 200 : 900;
	return 1;
}
static double UG WaterLevel(void) { return 75; }
static int UG Aboard(int host, int other, int *piece, int *flies)
{
	if (other <= 0 || other >= 64 || !host || s_carrier[other] != host) return 0;
	*piece = s_attachedAt[other];
	*flies = other == 9;
	return 1;
}

static int s_builder[MAP_UNITS];              /* who built the unit on one of its pieces */
static int UG OnPiece(void *unit, int piece, int built)
{
	const int id = ((const Fake *)unit)->id;
	int i;
	for (i = 1; i < 64; i++)
		if (s_carrier[i] == id && s_attachedAt[i] == piece && (!built || s_builder[i] == id)) return i;
	return 0;
}

static int UG Passes(int from, int other, const UgFilter *f)
{
	if (PlayerOf(other) < 0 || PlayerOf(from) < 0) return 0;
	if (!(OwnerBit(s_player[from], s_player[other]) & (f->owners ? f->owners : UG_OWNER_ME))) return 0;
	if (f->builtBy && s_builder[other] != f->builtBy) return 0;
	if (f->name[0] && _stricmp(f->name, s_type[other] ? s_type[other] : Yarded(other) ? other & 1 ? "plane" : "tank" : "")) return 0;
	if (f->category[0] && strcmp(f->category, s_category[other] ? s_category[other] : "")) return 0;
	return f->within < 0 || abs(s_along[other] - s_along[f->near_]) <= f->within;
}
static int UG Units(int from, const UgFilter *f, int *ids, int room)
{
	int id, n = 0, i;
	for (id = 1; id < MAP_UNITS; id++)
		if (Passes(from, id, f) && (s_seen[id] || OwnerBit(s_player[from], s_player[id]) != UG_OWNER_ENEMY))
		{
			for (i = n < room ? n : room; f->near_ && i > 0 && abs(s_along[ids[i - 1]] - s_along[f->near_]) > abs(s_along[id] - s_along[f->near_]); i--)
				if (i < room) ids[i] = ids[i - 1];
			if (i < room) ids[i] = id;
			n++;
		}
	return n;
}
/* What a message starts in the units whose scripts are COB's. */
static void UG Tell(int from, int to, const UgFilter *f, const char *name, const int *values, int count)
{
	int id, i;
	for (id = 1; id < MAP_UNITS; id++)
	{
		char line[200];
		if (!s_cob[id] || (to ? id != to : !Passes(from, id, f))) continue;
		sprintf(line, "cob %d Msg_%s", id, name);
		for (i = 0; i < count; i++) sprintf(line + strlen(line), " %d", values[i]);
		LogLine(line);
	}
}
/* What the units sent to the other machines since Forget: handed back as if another machine sent it. */
static unsigned char s_sent[64][UG_MESSAGE];
static int s_sentSize[64], s_sentCount;
static void UG Send(void *unit, const unsigned char *bytes, int size)
{
	(void)unit;
	if (s_sentCount == 64 || size > UG_MESSAGE) return;
	memcpy(s_sent[s_sentCount], bytes, (size_t)size);
	s_sentSize[s_sentCount++] = size;
}

/* A unit's weapons: a laser at unit 9, a rocket at a point and reloading, none in the third slot, a
   stockpiled flak with nothing to aim at in the fourth. No weapon can hit the unit 12. */
static int s_prefer[UG_WEAPONS + 1], s_cleared[UG_WEAPONS + 1], s_stock = 2;
static int UG WeaponName(void *unit, int slot, char name[32])
{
	static const char *const names[] = { "", "LASER", "ROCKET", "", "FLAK" };
	(void)unit;
	if (slot < 1 || slot > 4 || !names[slot][0]) return 0;
	strcpy(name, names[slot]);
	return 1;
}
static int UG WeaponTarget(void *unit, int slot, int *other, double xyz[3])
{
	(void)unit;
	if (slot == 1) { *other = 9; return 1; }
	if (slot == 2) { xyz[0] = 10; xyz[1] = 20; xyz[2] = 30; return 2; }
	return 0;
}
static int UG WeaponReload(void *unit, int slot, int *stock)
{
	(void)unit;
	*stock = slot == 4 ? s_stock : -1;
	return slot == 3 ? -1 : slot == 2 ? 45 : 0;
}
static double s_spot[2];
static int UG WeaponCanHit(void *unit, int slot, int other, const double *xz) { (void)unit; (void)slot; return xz ? !other && xz[0] <= 100 : other == 9 || other == 5; }
static int UG WeaponPrefer(void *unit, int slot, int other, const double *xz)
{
	if ((other || xz) && !WeaponCanHit(unit, slot, other, xz)) return 0;
	if (xz) { s_spot[0] = xz[0]; s_spot[1] = xz[1]; }
	s_prefer[slot] = other;
	return 1;
}
static void UG WeaponClear(void *unit, int slot) { (void)unit; s_prefer[slot] = 0; s_cleared[slot]++; }

static int UG WeaponInfoOf(const char *name, LcWeaponInfo *out)
{
	if (_stricmp(name, "laser") && _stricmp(name, "rocket") && _stricmp(name, "flak")) return 0;
	strcpy(out->name, !_stricmp(name, "laser") ? "LASER" : !_stricmp(name, "rocket") ? "ROCKET" : "FLAK");
	strcpy(out->title, "A weapon");
	out->range = 300; out->reload = 1.5; out->damage = 40;
	out->turret = 1;
	return 1;
}

/* What the units build on their pieces: the units 40 to 47, a tank for an even number and a plane
   for an odd one. The game here builds nothing by itself: a test moves each build on. */
typedef struct FakeJob { int builder, id, piece, paused; double left, speed; } FakeJob;
static FakeJob s_jobs[8];
static int s_jobCount, s_nextBuilt = 40, s_finished[64], s_setDown;
static double s_setDownAt[2];
static int Yarded(int id) { return id >= 40 && id < s_nextBuilt; }
static FakeJob *JobOf(int id)
{
	int i;
	for (i = 0; i < s_jobCount; i++) if (s_jobs[i].id == id) return &s_jobs[i];
	return NULL;
}
static double DoneOf(int id) { const FakeJob *j = JobOf(id); return j ? 1 - j->left : 1; }
static void JobEnds(int id, int finished)
{
	FakeJob *j = JobOf(id);
	if (!j) return;
	*j = s_jobs[--s_jobCount];
	s_finished[id] = finished;
	if (!finished) s_carrier[id] = 0;
}
static int UG Jobs(void *unit, UgJob *out, int room)
{
	int i, n = 0;
	for (i = 0; i < s_jobCount; i++)
		if (s_jobs[i].builder == ((const Fake *)unit)->id)
		{
			if (n < room) { out[n].id = s_jobs[i].id; out[n].piece = s_jobs[i].piece; out[n].left = s_jobs[i].left; }
			n++;
		}
	return n;
}
static int UG Built(int other) { return other > 0 && other < 64 && (s_finished[other] || !Yarded(other)); }      /* only what a unit builds is ever unfinished */
static int s_reuse;     /* a cancelled build's number is the next one's, as the game's first free number is */
static int StartJob(int builder, const char *name, int piece)
{
	FakeJob *j = &s_jobs[s_jobCount++];
	if ((s_nextBuilt & 1) != !strcmp(name, "plane")) s_nextBuilt++;
	j->builder = builder; j->id = s_nextBuilt++; j->piece = piece; j->paused = 0; j->left = 1; j->speed = 1;
	s_carrier[j->id] = builder;
	s_attachedAt[j->id] = piece;
	s_builder[j->id] = builder;
	s_player[j->id] = s_player[builder];
	return j->id;
}
static int UG Build(void *unit, const char *name, int piece, char *why)
{
	int i;
	if (strcmp(name, "tank") && strcmp(name, "plane")) { sprintf(why, "the unit does not build %s", name); return 0; }
	for (i = 1; i < 64; i++)
		if (s_carrier[i] == ((const Fake *)unit)->id && s_attachedAt[i] == piece) { strcpy(why, "the piece is taken"); return 0; }
	return StartJob(((const Fake *)unit)->id, name, piece);
}
static int UG JobDoes(void *unit, int id, int what, double value, char *why)
{
	FakeJob *j = JobOf(id);
	if (!j || j->builder != ((const Fake *)unit)->id) { strcpy(why, "this unit builds no such unit"); return 0; }
	if (what == UG_JOB_SPEED) j->speed = value;
	else if (what == UG_JOB_PAUSE) j->paused = value != 0;
	return 1;
}
static int UG Queued(void *unit, UgQueued *out, int room)
{
	(void)unit;
	if (room > 0) { strcpy(out[0].name, "TANK"); out[0].count = 3; }
	if (room > 1) { strcpy(out[1].name, "PLANE"); out[1].count = 1; }
	return 2;
}
static int UG SetDown(void *unit, int other, const double *xz, char *why)
{
	(void)unit;
	if (s_blocked) { strcpy(why, "no free ground there"); return 0; }
	s_carrier[other] = 0;
	s_setDown++;
	s_setDownAt[0] = xz ? xz[0] : -1;
	s_setDownAt[1] = xz ? xz[1] : -1;
	return 1;
}

static int s_removed;
static int UG RemoveBuilt(void *unit, int other, char *why)
{
	if (other <= 0 || other >= 64 || s_carrier[other] != ((const Fake *)unit)->id) { strcpy(why, "this unit does not carry it"); return 0; }
	if (JobOf(other)) { JobEnds(other, 0); if (s_reuse) s_nextBuilt = other; }
	s_carrier[other] = 0;
	s_finished[other] = 0;
	s_player[other] = 0;
	s_removed++;
	return 1;
}

/* How a unit moves: what a script set, as the game was told. */
static int s_layer, s_moved, s_becameCount;
static double s_limits[3] = { -1, -1, -1 }, s_goTo[2];
static int UG Layer(void *unit) { (void)unit; return s_layer; }
static int UG Limit(void *unit, int what, double value, char *why)
{
	(void)unit;
	if (what == UG_LIMIT_ALTITUDE && s_layer != UG_LAYER_AIR && value >= 0) { strcpy(why, "the unit is no aircraft"); return 0; }
	s_limits[what] = value;
	return 1;
}
static int s_bar = -1;
static int s_barOf;
static unsigned char s_limitWire[27];       /* the limits a unit sent, M_LIMIT */
static int LimitsSent(void)
{
	int k, n = 0;
	for (k = 0; k < s_sentCount; k++)
		if (s_sent[k][0] == 6) { n++; if (s_sentSize[k] == (int)sizeof s_limitWire) memcpy(s_limitWire, s_sent[k], sizeof s_limitWire); }
	return n;
}
static int UG HealthBar(int id, int shown, char *why) { (void)why; s_barOf = id; s_bar = shown; return 1; }
static int UG Moves(void *unit, int what, const double *xz, char *why)
{
	(void)unit;
	if (what >= UG_MOVE_LAND && s_layer == UG_LAYER_CARRIED) { strcpy(why, "the unit is carried"); return 0; }
	s_moved = what + 1;
	if (xz) { s_goTo[0] = xz[0]; s_goTo[1] = xz[1]; }
	return 1;
}
static int UG Become(void *unit, const char *name, char *why)
{
	(void)unit;
	if (strcmp(name, "boat")) { sprintf(why, "there is no unit named %s", name); return 0; }
	s_becameCount++;
	s_player[89] = 3; s_type[89] = "boat"; s_category[89] = "";
	return 89;
}

static char s_formed[256], s_changed[64];
static double s_changeSeconds;
static int UG Form(int kind, const char *name, const char *unit, char *why)
{
	char line[80];
	sprintf(line, "%s=%s;", name, unit);
	strcat(s_formed, line);
	if (!strcmp(unit, "ROCK")) { strcpy(why, "it is a building"); return 0; }
	if (_stricmp(name, unit)) UgHostHoldKind(kind);
	return 1;
}
static int UG Change(void *unit, const char *name, double seconds, char *why)
{
	(void)unit;
	if (!strcmp(name, "SHIFTER")) { strcpy(why, "SHIFTER cannot stand here"); return 0; }
	strcpy(s_changed, name);
	s_changeSeconds = seconds;
	return 1;
}

static int s_tookFrom, s_tookTo, s_tookHealth;
static int s_begunBy, s_begun;
static void UG Begun(int from, int id) { s_begunBy = from; s_begun = id; }
static int s_placedBy, s_placed, s_placedAt[3];
static void UG PlacedAt(int from, int id, const int at[3]) { s_placedBy = from; s_placed = id; memcpy(s_placedAt, at, sizeof s_placedAt); }
static void UG Became(int id, int old, int health) { s_tookFrom = old; s_tookHealth = health; s_tookTo = id; }

static UgTask s_task;
static int s_taskOf, s_mother[MAP_UNITS], s_kept = -1;
static int UG Task(void *unit, int drone, const UgTask *t, char *why)
{
	(void)unit;
	if (t->what == UG_TASK_GOTO && t->points[0][0] > 500) { strcpy(why, "out of the drones' range"); return 0; }
	s_task = *t;
	s_taskOf = drone;
	LogLine(t->what == UG_TASK_GOTO ? "T goto" : t->what == UG_TASK_ATTACK ? "T attack" : t->what == UG_TASK_STRIKE ? "T strike" : t->what == UG_TASK_GUARD ? "T guard"
	        : t->what == UG_TASK_PATROL ? "T patrol" : t->what == UG_TASK_HALT ? "T halt" : t->what == UG_TASK_DOCK ? "T dock" : t->what == UG_TASK_REPAIR ? "T repair"
	        : t->what == UG_TASK_RECLAIM ? "T reclaim" : t->what == UG_TASK_KEEP ? "T keep" : "T ?");
	return 1;
}
static int UG MotherOf(int other) { return other > 0 && other < MAP_UNITS ? s_mother[other] : 0; }
static int UG LayerOfOther(int other) { (void)other; return UG_LAYER_AIR; }
static int UG OrderOfUnit(int other, UgOrder *out) { (void)other; strcpy(out->kind, "Moving"); return 1; }
static int UG Reserved(void *unit, int piece) { (void)unit; return piece == s_kept; }
static Fake *FakeOf(int id);
static int UG GetOf(int other, int id, int *value)
{
	Fake *f = FakeOf(other);
	if (f) *value = Get(f, id, 0, 0, 0, 0);
	return f != NULL;
}

static const UgGame GAME = { LogLine, Read, Release, UnitsOwn, GameTime, Random, HasPiece, Turn, Move, Spin, StopSpin, SetFlag, Angle, Offset,
                             Turning, Moving, Rest, Step, PiecePosition, Explode, Emit, Get, Set, Answer, Armed, About, Carrier,
                             Carried, Attach, Drop, { InfoOf, InfoCount, InfoAt, NULL, WeaponInfoOf }, Mine, PlayerFacts, Place, Order, Other, GetOf, WaterLevel, Aboard, OnPiece,
                             PlayerOf, Passes, Units, Tell, Send, WeaponName, WeaponTarget, WeaponReload, WeaponCanHit, WeaponPrefer, WeaponClear,
                             Jobs, Built, Build, JobDoes, Queued, SetDown, RemoveBuilt,
                             Layer, Limit, Moves, Become, Form, Change, Became, Begun, PlacedAt, HealthBar,
                             Task, MotherOf, LayerOfOther, OrderOfUnit, Reserved };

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
static int Times(const char *text)
{
	const char *at = s_log;
	int n = 0;
	for (; (at = strstr(at, text)) != NULL; at += strlen(text)) n++;
	return n;
}
/* The first logged line that has `text`, from there to its end; empty with none. */
static void LoggedLine(const char *text, char *out, size_t size)
{
	const char *at = strstr(s_log, text);
	size_t n = 0;
	if (at) while (at[n] && at[n] != '\n' && n + 1 < size) n++;
	if (at) memcpy(out, at, n);
	out[n] = 0;
}
static void Forget(void) { s_log[0] = 0; s_answerCount = 0; s_sentCount = 0; }

/* How many times errors whose text has `text` were made, all of them. */
static int Errors(const char *kind, const char *text)
{
	UgError e;
	int i, n = 0;
	for (i = 0; UgHostErrors(i, &e); i++)
		if (!strcmp(e.kind, kind) && strstr(e.text, text)) n += e.count;
	return n;
}

/* The newest error whose text has `text`; its count, or 0. */
static int Error(const char *kind, const char *text)
{
	UgError e;
	int i;
	for (i = 0; UgHostErrors(i, &e); i++)
		if (!strcmp(e.kind, kind) && strstr(e.text, text)) return e.count;
	return 0;
}

static Fake *s_units[64];
static int s_unitCount;
static const char *s_kinds[64];
static Fake *FakeOf(int id)
{
	int i;
	for (i = s_unitCount - 1; i >= 0; i--) if (s_units[i]->id == id && s_units[i]->script) return s_units[i];
	return NULL;
}

static Fake *Make(int kind, int pieces, int id)
{
	Fake *f = (Fake *)calloc(1, sizeof *f);
	f->count = pieces;
	f->id = id;
	f->health = 60;
	f->name = kind > 0 && kind < 64 ? s_kinds[kind] : "";
	if (id < MAP_UNITS && !s_player[id]) s_player[id] = 2;
	Rest(f);
	f->rested = 0;
	f->script = UgHostCreate(kind, f, id);
	if (f->script && s_unitCount == sizeof s_units / sizeof s_units[0]) { printf("FAIL the test has more units than it has room for\n"); exit(1); }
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
	const int args[4] = { a0, a1, 0, 0 };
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
	static const char *const worker[] = { "base", "pad1", "pad2", "nano", "link" };
	const int kind = UgHostLoadKind(name, strstr(name, "worker") ? worker : !strcmp(name, "timed") ? timed : !strcmp(name, "cobnames") ? cob
	                                      : !strcmp(name, "docexample") ? doc : tank, count);
	if (kind > 0 && kind < 64) s_kinds[kind] = name;
	UgHostRunKind(kind);
	return kind;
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
	Check(Logged("report 11 TANK 1 0 1 7 "), "tank: a thread slept a second and got its argument");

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

	Check(Query(a, "AimFromPrimary", -1, NULL) == 1, "tank: the aim is measured from the piece that script.AimFrom is");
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
	Check(Query(a, "QuerySecondary", 5, NULL) == 3, "tank: each weapon takes its own turns");

	Call(a, "RockUnit", 0, -800, 0, 0);
	Call(a, "HitByWeapon", 0, 400, 0, 0);
	Call(a, "TargetCleared", 0, 0, 0, 0);
	Ticks(1);
	Forget();
	Call(a, "Activate", 0, 0, 0, 1);
	Check(Logged(" 1 90 90 90 0 nil 1.5 -22"), "tank: TargetLost, Rocked and Hit got the weapon, the directions and the tilts, and self.longestReload the seconds");
	Check(Logged("report 11 TANK 1 1 "), "tank: one shot counted");

	Check(Query(a, "Killed", 20, &wreck) == 20 && wreck == 1, "tank: Killed lightly leaves the first wreck");
	Check(a->exploded == 2 && a->explodeFlags == 32, "tank: Killed threw two pieces (%d, %d)", a->exploded, a->explodeFlags);
	Query(a, "Killed", 40, &wreck);
	Check(wreck == 2, "tank: Killed harder leaves the second");
	Query(a, "Killed", 100, &wreck);
	Check(wreck == 0, "tank: Killed outright leaves none");
	Check(Call(a, "Nonsense", 0, 0, 0xA4, 0) == 0 && Query(a, "Nonsense", 0, NULL) == -1, "tank: a name the host does not know is refused");

	/* the file is edited: without Reloaded, every unit starts again */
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
	Check(UgHostReloadKind(kind) == 1 && a->rested == 1, "reload: with Reloaded the pieces stay as they were");
	Call(a, "Activate", 0, 0, 0, 1);
	Check(Logged("report4 11 true kept 1"), "reload: Reloaded got each unit with what it kept");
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

static int Asked(Fake *f, const char *name, int io[4])
{
	io[0] = io[1] = io[2] = io[3] = -9;
	return UgHostQuery(f->script, name, io);
}

/* What the engine asks of a unit that moves, builds, carries and has pads. */
static void Worker(void)
{
	const int kind = Kind("worker", 5), cob = Kind("cobworker", 5);
	Fake *a = Make(kind, 5, 31), *b = Make(cob, 5, 32);
	int io[4];
	Check(kind > 0 && UgHostKindRuns(kind) && cob > 0 && UgHostKindRuns(cob), "worker: the files load");
	Call(a, "Create", 0, 0, 0, 1);
	Forget();
	Call(a, "MoveRate2", 0, 0, 0, 1);
	Call(a, "SETSFXOCCUPY", 3, 0, 0, 1);
	Call(a, "StartBuilding", 16384, -8192, 0, 0);
	Call(a, "StopBuilding", 0, 0, 0, 0);
	Call(a, "SetSpeed", 2016, 0, 0, 0);
	Call(a, "SetDirection", 49152, 0, 0, 0);
	Call(a, "SetSpeed", 320, 0, 0, 0);
	Call(a, "TakeDamage", 45, 0, 0, 0);
	Call(a, "BeginTransport", 163840 * 6, 0, 0, 1);
	Call(a, "EndTransport", 0, 0, 0, 1);
	Ticks(1);
	Call(a, "FirePrimary", 0, 0, 0, 1);
	Check(Logged("worker pace 2") && Logged("worker surface 3"), "worker: PaceChanged gets the pace and SurfaceChanged the surface, whatever the name's letter case");
	Check(Logged("worker build 90 -45") && Logged("worker stop"), "worker: StartBuilding gets its angles in degrees");
	Check(Logged("worker metal 2016") && Logged("worker wind 20 -90"), "worker: a speed is the metal until the wind's heading has come, and the wind after");
	Check(Logged("worker damaged 540") && Logged("worker begin 6") && Logged("worker end"), "worker: Damaged gets the health left in points, StartTransport a height to move a piece by");

	Check(Asked(a, "QueryNanoPiece", io) && io[0] == 3 && Asked(a, "QueryNanoPiece", io) && io[0] == 4 && Asked(a, "QueryBuildInfo", io) && io[0] == 1, "worker: the pieces of NanoFrom take turns, and a plant builds on its hardpoint");
	a->about = 40;
	s_player[40] = 2; s_type[40] = "TANK"; s_along[40] = 1000;
	Check(Asked(a, "QueryTransport", io) && io[0] == 4, "worker: ChooseHardpoint gives the seat of a unit to carry");
	s_unarmed = 2;
	Check(!Asked(a, "QuerySecondary", io) && io[0] == -9 && !Asked(a, "AimFromSecondary", io) && io[0] == -9,
		"worker: a slot with no weapon is not asked of the script, and the engine's own answer stays");
	s_unarmed = 0;
	Check(Asked(a, "QueryLandingPad", io) && io[0] == 2 && io[1] == 3 && io[2] == -1 && io[3] == -1, "worker: the hardpoints that hold aircraft are its pads, and there is no pad for the rest");

	Forget();
	s_refused = 1;
	Call(a, "TransportPickup", 40, 0, 0, 1);
	Call(a, "FirePrimary", 0, 0, 0, 1);
	Check(Logged("worker attach false the game did not take it") && !s_carrier[40], "worker: Attach says so when the game does not take the unit");
	s_refused = 0;
	Forget();
	Call(a, "TransportPickup", 40, 0, 0, 1);
	Call(a, "FirePrimary", 0, 0, 0, 1);
	Check(Logged("worker pickup 40 unit 40 true"), "worker: Pickup gets the unit, equal to the one ChooseHardpoint got");
	Check(Logged("worker attach true nil") && s_carrier[40] == 31 && s_attachedAt[40] == 4 && Logged("worker carried 1 40 passenger link unit 40"), "worker: Attach puts it on the free seat, and it is a passenger there");
	Forget();
	s_blocked = 1;
	Call(a, "TransportDrop", 40, 0, 0, 1);
	Call(a, "FirePrimary", 0, 0, 0, 1);
	Check(Logged("worker detach false the ground under it is not free 1") && s_carrier[40] == 31, "worker: Detach says so when the unit cannot stand where it is held, and still carries it");
	s_blocked = 0;
	Forget();
	{   /* as the engine starts it: one word counted, and the place in the second (0x4069BF) */
		const int words[4] = { 40, (1200 << 16) + 3400, 0, 0 };
		UgHostCall(a->script, "TransportDrop", 1, words, 0, 1);
	}
	Call(a, "FirePrimary", 0, 0, 0, 1);
	Check(Logged("worker detach true nil 0") && !s_carrier[40] && Logged("worker again false this unit does not carry it"), "worker: Detach sets it down, once");
	Check(Logged("worker drop at 1200 3400"), "worker: Drop is told where the order says to set the unit down");

	Forget();
	s_carrier[41] = 99;
	a->values[2] = 1;
	a->values[3] = 2;
	Call(a, "TargetCleared", 0, 0, 0, 1);
	Check(a->values[1] == 0 && a->values[5] && a->values[6] && a->values[18] && a->values[19] && !a->values[20], "worker: the setters set COB's values");
	Ticks(2);
	Call(a, "FirePrimary", 0, 0, 0, 1);
	Check(Logged("worker on false") && Logged("worker set true true true true true true"), "worker: and the readers read them");
	Check(Logged("worker get 0 0 1 0 3000") && Logged("worker orders maneuver atwill"), "worker: Get and Set take COB's numbers; the standing orders have names");
	Check(Logged("worker map 300 5 0"), "worker: the ground's height, a distance and an angle");
	Check(Logged("worker activate false") && Logged("worker deactivate false") && Logged("worker slept"),
		"worker: SetOn has the game start Activate and Deactivate from inside the call; they run at the next tick, and the thread goes on");
	Check(Logged("worker slept"), "worker: and the thread goes on after its Sleep");
	Forget();
	Call(a, "StopMoving", 0, 0, 0, 1);
	Call(a, "FirePrimary", 0, 0, 0, 1);
	Check(Logged("worker attach nearby false it is no finished unit of your player nearby, and the game has not given it to carry") && Logged("worker attach self false a unit does not carry itself"),
		"worker: a unit far away is not taken without the game's order");
	s_along[40] = 200;
	Forget();
	Call(a, "StopMoving", 0, 0, 0, 1);
	Call(a, "FirePrimary", 0, 0, 0, 1);
	Check(Logged("worker attach nearby true nil") && Logged("worker attach hidden true nil") && Logged("worker attach by name true nil") && Logged("worker attach on base true nil"),
		"worker: one of the player's nearby is, on a free seat, out of sight, on a hardpoint by its name or on any piece");
	Check(Logged("worker attach on pad1 false the hardpoint pad1 holds what is built there"), "worker: but not on a hardpoint for what is built there");
	s_refused = 2;
	Forget();
	Call(a, "StopMoving", 0, 0, 0, 1);
	Call(a, "FirePrimary", 0, 0, 0, 1);
	Check(Logged("worker attach nearby false a building is not carried"), "worker: the game's refusal is the reason");
	s_refused = 0;
	s_player[40] = 3;
	Forget();
	Call(a, "StopMoving", 0, 0, 0, 1);
	Call(a, "FirePrimary", 0, 0, 0, 1);
	Check(Logged("worker attach nearby false it is no finished unit of your player"), "worker: and no other player's");
	s_player[40] = s_along[40] = 0; s_type[40] = NULL;
	Forget();
	Call(a, "AimPrimary", 0, 0, 0xF1, 1);
	Check(Answered(0xF1) == 1 && Logged("worker bad false false false false false"), "worker: a number is not a unit, and each wrong argument is an error of the call alone");

	Forget();
	Call(b, "MoveRate2", 0, 0, 0, 1);
	Call(b, "setSFXoccupy", 2, 0, 0, 1);
	Call(b, "SetDirection", 100, 0, 0, 1);
	Call(b, "SetSpeed", 7, 0, 0, 1);
	Call(b, "TakeDamage", 45, 0, 0, 1);
	Call(b, "TransportPickup", 12, 0, 0, 1);
	Call(b, "Activate", 0, 0, 0, 1);
	Check(Logged("cobworker rate2, occupy 2, direction 100, speed 7, damage 45, pickup 12"), "cob names: the rest of the game's calls reach a port under COB's names, with COB's numbers");
	Check(Asked(b, "QueryNanoPiece", io) && io[0] == 3 && Asked(b, "QueryBuildInfo", io) && io[0] == 2 && Asked(b, "QueryTransport", io) && io[0] == 4,
		"cob names: and its queries");
	Check(Asked(b, "QueryLandingPad", io) && io[0] == 2 && io[1] == 1 && io[2] == -1, "cob names: QueryLandingPad's pieces, as COB gives several");
	Check(!Call(b, "StartBuilding", 0, 0, 0, 0) && !Asked(b, "SweetSpot", io) && io[0] == -9, "cob names: what the script lacks is not answered, and the engine's own answer stays");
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
	      "hostile: the unit lived through it, its other thread ran once, and Game.Random was refused while the file loaded (%d, %d)", alive, other);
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

/* A script whose instructions are few and slow: what they do in C counts, so the count ends each such
   call, at the same instruction on every machine. The clock ends nothing: it only says so. */
static void Stall(void)
{
	static const struct { int heading; const char *what; } SLOW[] = {
		{ 130, "a text reversed" }, { 135, "a text repeated" }, { 140, "a text joined to another" },
		{ 145, "texts joined by table.concat" }, { 150, "two texts compared" }, { 155, "a plain find" },
		{ 160, "a table.insert at the front of a long table" }, { 165, "long tables made" } };
	const int kind = Kind("stall", 5);
	Fake *a = Make(kind, 5, 47);
	DWORD began;
	int i;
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
	Check(Answered(0xE3) == 0 && Error("stall", "stall.lua:43: ran too long") == 1, "stall: a sort of twenty thousand is counted, and is over the count");
	Check(UgHostKindRuns(kind), "stall: the script runs on after those");

	for (i = 0; i < (int)(sizeof SLOW / sizeof SLOW[0]); i++)
	{
		const int errors = Errors("stall", "ran too long");
		Forget();
		began = GetTickCount();
		Call(a, "AimPrimary", SLOW[i].heading * DEGREE, 0, 0xF0 + i, 0);
		Ticks(1);
		began = GetTickCount() - began;
		Check(Answered(0xF0 + i) == 0 && Errors("stall", "ran too long") == errors + 1 && began < 400,
			"stall: %s for ever is ended by the count (%u ms)", SLOW[i].what, (unsigned)began);
	}
	Check(UgHostKindRuns(kind) && !Logged("held the game"), "stall: the script runs on after them all, and the clock said nothing");

	{   /* SET enters the host from inside the call, on the owner's machine alone: the call ends at the same instruction
	       without it. It queues Activate; or runs it at once, Lua inside the call, which then enters the host again from
	       there, once in a loop that never ends. The queue fills, so the errors pass the 100 the host lists: the answer tells. */
		static const char *HOW[] = { "where SET starts Activate each time", "where SET starts nothing",
		                             "where SET runs Activate at once", "where Activate loops inside it for ever" };
		static const int HEADING[] = { 170, 170, 170, 172 };
		char owner[64] = "", other[64] = "", now[64] = "", deep[64] = "";
		char *const flipped[] = { owner, other, now, deep };
		DWORD took[4];
		for (i = 0; i < 4; i++)
		{
			s_noActivate = i == 1;
			s_nowActivate = i >= 2;
			Forget();
			began = GetTickCount();
			Call(a, "AimPrimary", HEADING[i] * DEGREE - DEGREE / 2, 0, 0xD0 + i, 0);
			Ticks(1);
			took[i] = GetTickCount() - began;
			Check(Answered(0xD0 + i) == 0 && took[i] < 3000,
				"stall: a switch thrown for ever is ended by the count, %s (%u ms)", HOW[i], (unsigned)took[i]);
			s_nowActivate = 0;
			Forget();
			Call(a, "AimPrimary", 10 * DEGREE, 0, 0xD8 + i, 0);
			Ticks(1);
			LoggedLine("stall flips", flipped[i], sizeof owner);
		}
		s_noActivate = 0;
		Check(owner[0] && !strcmp(owner, other) && !strcmp(now, other) && !strcmp(deep, other),
			"stall: and at the same turn of the loop every way (%s, %s, %s, %s)", owner, other, now, deep);
		for (i = 0; i < 3; i++)
		{   /* print's 200 lines are the call's own: the calls inside it write from lines of their own */
			s_noActivate = i == 1;
			s_nowActivate = i == 2;
			Forget();
			Call(a, "AimPrimary", 167 * DEGREE, 0, 0xE8 + i, 0);
			Ticks(1);
			s_nowActivate = 0;
			Check(Logged("stall line 200") && !Logged("stall line 201") && (i < 2 || Logged("stall activated")),
				"stall: a call writes 200 lines, %s", HOW[i]);
		}
		s_noActivate = 0;
	}

	Forget();
	s_slowTurn = 1;
	Call(a, "AimPrimary", 175 * DEGREE, 0, 0xE5, 0);
	Ticks(1);
	s_slowTurn = 0;
	Check(Answered(0xE5) == 1 && Logged("[Units] stall: one call held the game for over a second; it was not ended for that"),
		"stall: a call the clock finds slow runs to its end, and is said");
	Forget();
	s_slowTurn = 1;
	Call(a, "AimPrimary", 175 * DEGREE, 0, 0xE6, 0);
	Ticks(1);
	s_slowTurn = 0;
	Check(Answered(0xE6) == 1 && !Logged("held the game"), "stall: and is said once");
	Check(UgHostReloadKind(kind) == 1 && UgHostKindRuns(kind), "stall: loaded again, it runs");
	Forget();
	Call(a, "AimPrimary", 10 * DEGREE, 0, 0xE7, 0);
	Ticks(2);
	Check(Answered(0xE7) == 1 && Logged("stall sorted") && Logged("stall alive"), "stall: and its units answer again");
}

static void Nest(void)
{
	const int kind = Kind("nest", 5);
	Fake *a = Make(kind, 5, 48);
	DWORD began;
	Call(a, "Create", 0, 0, 0, 1);
	Forget();
	s_nowActivate = s_nowDeep = 1;
	began = GetTickCount();
	Call(a, "AimPrimary", 10 * DEGREE, 0, 0xEC, 0);
	Ticks(1);
	began = GetTickCount() - began;
	s_nowActivate = s_nowDeep = 0;
	Check(Answered(0xEC) == 1 && Logged("nest done 1\n") && began < 3000,
		"nest: calls three deep share one count: once spent, the later ones end at once (%u ms)", (unsigned)began);
	Check(UgHostKindRuns(kind), "nest: the script runs on");
}

static void Meddler(void)
{
	const int kind = Kind("meddler", 5);
	Fake *a = Make(kind, 5, 51), *b = Make(kind, 5, 52);
	Call(a, "Create", 0, 0, 0, 1);
	Call(b, "Create", 0, 0, 0, 1);
	Forget();
	Call(b, "Activate", 0, 0, 0, 1);
	Check(Logged("clock false true false") && !Error("meddler", "Log"), "meddler: the clock and a unit's fields are not to be written, and what a file does to Game stays in it");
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

/* A saved game: a unit's table as bytes, and back in a unit made again. */
static void Saved(void)
{
	static unsigned char bytes[1 << 16], spoiled[1 << 16];
	const int kind = Kind("keeper", 5);
	Fake *a = Make(kind, 5, 71), *b, *c;
	const void *kept;
	size_t size = 0, deepSize = 0, i;
	unsigned seed = 99;
	int refused = 0;
	Call(a, "Create", 0, 0, 0, 1);
	Call(a, "Activate", 0, 0, 0, 1);
	Call(a, "TransportPickup", 9, 0, 0, 1);
	kept = UgHostKeep(a->script, &size);
	Check(kept && size > 1000 && size < sizeof bytes, "saved: a unit's table is kept as bytes (%u)", (unsigned)size);
	if (!kept || size >= sizeof bytes) return;
	memcpy(bytes, kept, size);

	b = Make(kind, 5, 72);                      /* the load: the unit is made again, and its Create starts */
	Call(b, "Create", 0, 0, 0, 1);
	Forget();
	UgHostRestore(b->script, bytes, size);
	Check(!Logged("loaded"), "saved: Loaded waits for the unit's tick");
	Ticks(1);
	Check(Logged("loaded 72 KEEPER 7 set by Create 3 true false 0.5 xyz bottom true true true turret base ntf nil true first 1 true 1000 unit 9 nil"),
		"saved: numbers, texts, true and false, lists, tables in tables, a table held twice, the unit's own table, pieces, pieces as keys, "
		"a weapon's table and a unit come back; a function and a table as a key do not; the id is the new unit's, and what only Create set stays");
	Check(b->angle[1][1] != 0 || b->target[1][1] != 0, "saved: a piece that came back is the unit's piece");

	c = Make(kind, 5, 73);                      /* a save without the table */
	Call(c, "Create", 0, 0, 0, 1);
	Forget();
	UgHostRestore(c->script, NULL, 0);
	Ticks(1);
	Check(Logged("loaded 73 KEEPER 1 set by Create nil "), "saved: with nothing kept, Loaded runs on what Create set");

	Call(a, "StartMoving", 0, 0, 0, 1);
	kept = UgHostKeep(a->script, &deepSize);
	Check(kept && Error("keeper", "over 48 deep") == 1, "saved: tables past 48 deep are left out, and it is said");
	if (kept && deepSize < sizeof spoiled)
	{
		memcpy(spoiled, kept, deepSize);
		Forget();
		UgHostRestore(b->script, spoiled, deepSize);
		Call(b, "StopMoving", 0, 0, 0, 1);
		Check(Logged("depth 47"), "saved: and the tables above them come back");
	}
	Call(a, "Deactivate", 0, 0, 0, 1);
	Check(!UgHostKeep(a->script, &deepSize) && !deepSize && Error("keeper", "over 256 KB") == 1, "saved: a table over 256 KB is not kept, and it is said");

	for (i = 0; i < size; i++)
	{   /* cut short anywhere, nothing is put back */
		Forget();
		UgHostRestore(c->script, bytes, i);
		Ticks(1);
		refused += Logged("loaded 73 KEEPER 1 set by Create nil ");
	}
	Check(refused == (int)size && Error("keeper", "is not whole") >= 1, "saved: bytes cut short at any length put nothing back, and it is said (%d of %u)", refused, (unsigned)size);
	for (i = 0; i < 4000; i++)
	{   /* and any byte changed is survived */
		memcpy(spoiled, bytes, size);
		seed = seed * 1103515245u + 12345u;
		spoiled[4 + (seed >> 8) % (size - 4)] = (unsigned char)(seed >> 24);
		if (i % 3 == 0) { seed = seed * 1103515245u + 12345u; spoiled[4 + (seed >> 8) % (size - 4)] ^= (unsigned char)(1u << ((seed >> 20) & 7)); }
		UgHostRestore(c->script, spoiled, size);
	}
	Forget();
	Ticks(1);
	Check(Logged("loaded 73 KEEPER "), "saved: four thousand spoiled copies are survived, and the unit's script runs on");
}

/* What a script reads of its unit, of other units, of the map and of the unit types. */
/* self:Call: the called function has a turn of its own, and the caller goes on when it has ended. */
static void Caller(void)
{
	const int kind = Kind("caller", 5);
	Fake *a = Make(kind, 5, 82);
	Forget();
	Call(a, "Create", 0, 0, 0, 1);
	Check(Logged("before") && Logged("child 1") && !Logged("child end") && !Logged("after"),
	      "call: the called function runs in the turn it is called in, its slot coming after its caller's, and the caller waits");
	Forget();
	Ticks(1);
	Check(Logged("child end 1") && !Logged("after"), "call: a caller whose slot comes before the called one's does not go on in the turn that one ends in");
	Call(a, "Activate", 0, 0, 0, 1);            /* takes the ended thread's slot: the caller is not held by it */
	Check(Logged("after") && Logged("asked") && strstr(s_log, "after") < strstr(s_log, "asked"),
	      "call: it goes on in the unit's next turn, which a start of the game's is too, in the order of the slots");
	Check(!Logged("woken"), "call: and waits again for the next it calls");
	Forget();
	Ticks(1);
	Check(Logged("signalled") && !Logged("woken") && !Logged("never"), "call: a signal ends the called function");
	Ticks(1);
	Check(Logged("woken") && !Logged("never"), "call: and its caller, which does not listen for it, goes on");
	Check(!Error("caller", ""), "call: with no error");
}

/* On the map: the unit's player (1..), its category and how far along it stands. */
static Fake *Placed(int kind, int id, int player, const char *type, const char *category, int along)
{
	Fake *f = Make(kind, 5, id);
	s_player[id] = player;
	s_type[id] = type;
	s_category[id] = category;
	s_along[id] = along;
	return f;
}

/* script.forms: the unit types that run the script, and what Become does with a form's name. */
static void Forms(void)
{
	int kind;
	Fake *a;
	Forget();
	s_formed[0] = 0;
	kind = Kind("shifter", 5);
	Check(kind && !strcmp(s_formed, "shifter=SHIFTER;shifter=BOAT;shifter=ROCK;"), "forms: the game is asked for each, by name (%s)", s_formed);
	Check(Error("shifter", "script.forms: stone cannot be ROCK: it is a building") == 1, "forms: one the game does not take is said, and the script runs");
	a = Make(kind, 5, 98);
	Check(UgHostFormSeconds(a->script, "boat") == 1.5 && UgHostFormSeconds(a->script, "SHIFTER") == 1 && UgHostFormSeconds(a->script, "ROCK") == -1
	      && UgHostFormSeconds(a->script, "tank") == -1, "forms: how long each takes, a second unless it is said");
	Check(UgHostTypePiece("BOAT", "turret") == 1 && UgHostTypePiece("ROCK", "turret") == -2, "forms: a form's unit has the script's pieces");
	Call(a, "Create", 0, 0, 0, 1);
	Forget();
	s_becameCount = 0;
	Call(a, "Activate", 0, 0, 0, 1);
	Check(Logged("sea true nil 7") && !strcmp(s_changed, "BOAT") && s_changeSeconds == 1.5 && UgHostAsks(a->script) >= 0, "forms: Become gives self, and the script goes on");
	Check(Logged("stone false ROCK cannot be a form of this unit"), "forms: not one that the game did not take");
	Check(Logged("cave false SHIFTER cannot stand here"), "forms: the game's refusal is given");
	Check(Logged("boat unit 89") && s_becameCount == 1, "forms: a unit's own name still has another unit take its place");
	Check(Logged("values false") && Logged("carries no values to a form"), "forms: no values go to one");
	s_mine = 0;
	Forget();
	s_changed[0] = 0;
	Ticks(1);
	Call(a, "Deactivate", 0, 0, 0, 1);
	Check(Logged("copy false another machine decides for this unit") && !s_changed[0], "forms: another machine's copy changes by the game alone");
	s_mine = 1;
	s_player[89] = 0;
	Ticks(1);
	s_formed[0] = 0;
	Check(UgHostReloadKind(kind) && strstr(s_formed, "shifter=BOAT;"), "forms: asked for again after a reload");
	UgHostDropKind(kind);                       /* the hold of the second BOAT: the game takes one, the test's does not count */
	Check(!UgHostDropKind(kind) && UgHostKindRuns(kind) && UgHostDropKind(kind) && !UgHostKindName(kind), "forms: the script lives until the last unit type that runs it is gone");
}

/* What a player shares is kept beside a table too big, and the order of things after a load. */
static void Hoarder(void)
{
	static const unsigned char one[] = { 2, 7, 0, 3, 'a', 'b', 'c', 1 }, two[] = { 2, 9, 0, 3, 'a', 'b', 'c', 2 }, other[] = { 2, 9, 0, 3, 'a', 'b', 'd', 2 },
	                           told[] = { 1, 7, 0, 3, 'a', 'b', 'c', 1 };
	const int kind = Kind("hoarder", 5);
	Fake *a = Placed(kind, 95, 7, "HOARDER", "", 0), *b;
	size_t size = 0;
	int id;
	Call(a, "Create", 0, 0, 0, 1);
	Call(a, "Activate", 0, 0, 0, 1);
	Forget();
	Check(!UgHostKeep(a->script, &size) && Error("hoarder", "over 256 KB") == 1 && UgHostKeepShared(PlayerOf(95), &size) && size > 9,
	      "saved: a table over 256 KB does not take the player's shared values with it");

	Check(UgHostReplaces(two, sizeof two, one, sizeof one) && !UgHostReplaces(other, sizeof other, one, sizeof one)
	      && !UgHostReplaces(told, sizeof told, told, sizeof told) && !UgHostReplaces(two, sizeof two, one, 5), "message: a shared value set again replaces the one before it");
	b = Placed(kind, 96, 7, "HOARDER", "", 0);
	Call(b, "Create", 0, 0, 0, 1);
	id = StartJob(96, "tank", 1);
	Forget();
	UgHostRestore(b->script, NULL, 0);
	Ticks(2);
	Check(Logged("loaded, then the thread of Create") && Logged("build started true") && !Logged("96 the thread of Create went first"),
	      "saved: Loaded runs before a thread that Create left waiting, and before any event");

	/* the unit became another, which has the build now: it did not stop */
	Forget();
	s_carrier[id] = 95;
	Ticks(1);
	Check(!Logged("build stopped"), "become: the old unit is not told that a build which goes on under the new one stopped");
	s_carrier[id] = 0; s_player[id] = 0;
	Ticks(1);
}

/* The files Game.Include reads are those the game's unit check counts, and no other. */
static void Includer(void)
{
	static const char *const pieces[] = { "base" };
	int kind;
	Forget();
	kind = UgHostLoadKind("includer", pieces, 1);
	Check(kind && UgHostKindWaits(1) == kind && !UgHostKindRuns(kind) && !s_log[0], "load: a file is found, and not run yet");
	Check(UgHostRunKind(kind) && UgHostKindRuns(kind) && !UgHostKindWaits(1) && UgHostRunKind(kind), "load: it is run when the game says so, once");
	Call(Make(kind, 1, 97), "Create", 0, 0, 0, 1);
	Check(Logged("own false") && Logged("is a unit's own script"), "include: another unit's script is refused, and it is said why");
	Check(Logged("text false") && Logged("only .lua files"), "include: a file that is no .lua is refused");
	Check(Logged("empty false"), "include: and one with a folder of no name");
	Check(Logged("deep false") && Logged("more than 4 folders deep"), "include: and one over four folders deep");
}

static void Talker(void)
{
	const int kind = Kind("talker", 5);
	Fake *a = Placed(kind, 90, 1, "TALKER", "KBOT", 0);
	Fake *b = Placed(kind, 91, 1, "TALKER", "KBOT", 50);
	Fake *c = Placed(kind, 92, 1, "TALKER", "TANK", 500);
	Fake *foe = Placed(kind, 93, 2, "TALKER", "KBOT", 10);
	unsigned char kept[64][UG_MESSAGE], bad[UG_MESSAGE];
	int keptSize[64], keptCount, i, n;
	(void)c;
	s_player[94] = 1; s_type[94] = "ARMSOLAR"; s_category[94] = "KBOT"; s_along[94] = 20; s_cob[94] = 1;    /* a unit with a COB script */
	Call(a, "Create", 0, 0, 0, 1);
	Forget();
	Call(a, "Activate", 0, 0, 0, 1);
	Check(Logged("tell true") && !Logged("heard"), "talk: a message is sent at once and heard later");
	Check(Logged("eight true") && Logged("nine false") && Logged("up to 8 values"), "talk: eight values go, nine are refused");
	Ticks(1);
	Check(Logged("90 heard hello from 90: 1 2.5 three true false nil turret") && Times("heard hello") == 1,
	      "talk: a unit can send to itself, with its numbers, its text, true, false, nothing and a piece");
	Check(Logged("90 heard eight from 90: 1 2 3 4 5 6 7 8"), "talk: eight values arrive in their order");
	Check(s_sentCount == 2, "talk: each message went to the other machines once (%d)", s_sentCount);

	Ticks(31);
	Forget();
	Call(a, "Deactivate", 0, 0, 0, 1);
	Ticks(1);
	Check(Times("heard all from 90") == 3 && !Logged("93 heard"), "talk: {} reaches every unit of the player, and no other player's (%d)", Times("heard all from 90"));
	Check(Times("heard named from 90") == 3 && Times("heard kbots from 90") == 2 && !Logged("92 heard kbots"), "talk: a filter by type, and by category");
	Check(Times("heard near from 90") == 2 && !Logged("92 heard near") && Times("heard both from 90") == 2, "talk: a filter by distance, and two fields at once");
	Check(Logged("units 4") && Logged("some 3 4") && Logged("cob 94 Msg_all") && Times("cob 94") == 5, "talk: Game.Units lists the player's units, those without a Lua script too, and a message starts Msg_NAME in one of those");
	Check(Times("heard list from 90") == 3 && Logged("list true"), "talk: a list reaches the units in it that have a script");
	Check(Logged("empty true") && !Logged("heard empty"), "talk: an empty list of the game's reaches no one, where {} reaches all");
	Check(Logged("unit 90") && Logged("true") && Times("heard who") == 1, "talk: one unit, and a unit as a value");
	Check(Logged("90 piece true") && Times("heard piece") == 1, "talk: the unit's own table names it; a piece arrives as the receiver's");
	n = s_sentCount;
	Check(n == 8, "talk: a message to many is one on the wire (%d)", n);

	/* the other machine: the same bytes arrive for copies that are not this machine's */
	keptCount = s_sentCount;
	memcpy(kept, s_sent, sizeof kept);
	memcpy(keptSize, s_sentSize, sizeof keptSize);
	s_mine = 0;
	Ticks(1);
	Forget();
	for (i = 0; i < keptCount; i++) UgHostReceive(kept[i], (size_t)keptSize[i]);
	Check(!Logged("heard") && UgHostSender(kept[0], (size_t)keptSize[0]) == 90, "talk: what another machine sent is heard later too, and names its sender");
	Ticks(1);
	Check(Times("heard all from 90") == 3 && Times("heard kbots from 90") == 2 && Times("heard list from 90") == 3 && Logged("90 piece true")
	      && !Logged("93 heard"), "talk: there every copy hears what the unit's own machine heard");
	Forget();
	Call(a, "Activate", 0, 0, 0, 1);
	Call(a, "Deactivate", 0, 0, 0, 1);
	Call(a, "StartMoving", 0, 0, 0, 1);
	Ticks(1);
	Check(Logged("tell false another machine decides") && Logged("all false another machine decides") && Logged("set false another machine decides") && !Logged("heard") && !s_sentCount,
	      "talk: a copy that is not this machine's sends nothing and sets nothing");
	s_mine = 1;
	Ticks(31);

	/* bytes that are not whole */
	Forget();
	for (n = 0; n < keptCount; n++)
		for (i = 0; i < keptSize[n]; i++)
		{
			UgHostReceive(kept[n], (size_t)i);                 /* cut short */
			memcpy(bad, kept[n], (size_t)keptSize[n]);
			bad[i] ^= 0xFF;                                    /* one byte wrong */
			UgHostReceive(bad, (size_t)keptSize[n]);
			bad[i] = 0xFF;
			UgHostReceive(bad, (size_t)keptSize[n]);
			Ticks(1);                                          /* a unit has room for 64 at once */
		}
	memset(bad, 0xFF, sizeof bad);
	UgHostReceive(bad, sizeof bad);
	UgHostReceive(bad, 100000);
	UgHostReceive(NULL, 10);
	Ticks(2);
	Check(!Error("talker", "") && !Logged("93 heard"), "talk: bytes cut short or changed are heard as what they say or not at all, with no error, and never by another player");

	/* to other players' units, by what they are to the sender's */
	s_player[95] = 4; s_type[95] = "ARMSOLAR"; s_cob[95] = 1; s_category[95] = ""; s_along[95] = 30;
	s_player[96] = 2; s_type[96] = "CORSOLAR"; s_cob[96] = 1; s_category[96] = ""; s_along[96] = 40;
	Forget();
	Call(a, "EndTransport", 0, 0, 0, 1);
	Ticks(1);
	Check(Logged("foes true") && Logged("93 heard foes from 90: 5 true -2.6 unit 90 text") && Times("heard foes") == 1, "talk: owner = \"enemy\" reaches enemies, seen or not, and no one else");
	Check(Logged("cob 96 Msg_foes 5 1 -2 90") && Times("Msg_foes") == 1, "talk: a COB script gets up to four whole numbers: true as 1, a unit as its number");
	Check(Times("heard friends") == 3 && !Logged("93 heard friends") && Logged("cob 94 Msg_friends") && Logged("cob 95 Msg_friends") && Times("Msg_friends") == 2, "talk: owner takes a list, and an ally is one");
	Check(Logged("tooth true") && Logged("cob 94 Msg_tooth 1"), "talk: a message to one unit with a COB script");
	keptCount = s_sentCount;
	memcpy(kept, s_sent, sizeof kept);
	memcpy(keptSize, s_sentSize, sizeof keptSize);
	Forget();
	for (i = 0; i < keptCount; i++) UgHostReceive(kept[i], (size_t)keptSize[i]);
	Ticks(1);
	Check(keptCount == 3 && Times("heard foes") == 1 && Logged("cob 96 Msg_foes 5 1 -2 90") && Times("heard friends") == 3 && Times("Msg_friends") == 2, "talk: and the same on every machine");
	s_player[95] = s_player[96] = s_cob[95] = s_cob[96] = 0; s_type[95] = s_type[96] = NULL;
	Ticks(31);

	Forget();
	Call(a, "StartMoving", 0, 0, 0, 1);
	Check(Logged("written false") && Logged("set with self:SetShared"), "talk: player.shared is read, and SetShared sets");
	Check(Logged("set true") && Logged("same true") && Logged("text true") && Logged("gone true") && Logged("read 3 nil nil"),
	      "talk: a shared value is set, read at once, and taken away");
	Ticks(1);
	Check(Times("shared armour = 3 reads 3") == 3 && !Logged("93 shared"), "talk: every unit of the player is told, and no other player's (%d)", Times("shared armour = 3 reads 3"));
	Check(Times("shared armour") == 3 && Times("shared word = thirty-two bytes of text exactly") == 3 && Times("shared word = nil") == 3,
	      "talk: once for a value set twice; a text; and a name taken away");
	keptCount = s_sentCount;
	memcpy(kept, s_sent, sizeof kept);
	memcpy(keptSize, s_sentSize, sizeof keptSize);
	Forget();
	Call(foe, "StartMoving", 0, 0, 0, 1);
	Ticks(1);
	Check(Times("93 shared armour = 3") == 1 && Times("shared armour") == 1, "talk: each player has its own values");
	Forget();
	for (i = 0; i < keptCount; i++) UgHostReceive(kept[i], (size_t)keptSize[i]);
	Ticks(1);
	Check(Times("shared word = thirty-two") == 3 && Times("shared armour") == 0, "talk: a value from another machine is taken and told, an unchanged one is not told again");

	Ticks(31);
	Forget();
	Call(a, "StopMoving", 0, 0, 0, 1);
	Check(Logged("fast 10 a unit sends ten times a second"), "talk: ten a second");
	Ticks(31);
	Forget();
	Call(a, "StopMoving", 0, 0, 0, 1);
	Check(Logged("fast 10 "), "talk: and ten again the second after");
	Ticks(31);
	Check(Times("heard fast") == 10, "talk: and each of the ten was heard (%d)", Times("heard fast"));

	Forget();
	Call(a, "SetMaxReloadTime", 0, 0, 0, 1);
	Check(Times("bad name false") == 2 && Times("bad value false") == 2 && Logged("bad text false") && Logged("bad number false") && Logged("bad to false")
	      && Logged("bad filter false") && Logged("send it to a list from Game.Units") && Logged("bad within false") && Logged("bad owner false") && Logged("bad centre false") && Logged("bad near false") && Logged("bad list false") && Logged("bad shared false"),
	      "talk: a name, a value, a target or a filter that is none is an error the script can catch");
	Check(Logged("long false it is too long to send"), "talk: what is over 200 bytes is refused, and said");
	Ticks(40 * 34);
	Check(Logged("names 255"), "talk: a player has 256 names, the one it had among them");
	Ticks(2);
	Check(Error("talker", "on purpose") == 1, "talk: an error in Message is the receiver's, and the sender went on");

	/* a saved game: what a player's units share is kept apart from any unit */
	{
		static unsigned char first[1 << 17];
		const int player = PlayerOf(90);
		size_t firstSize = 0;
		const void *got;
		Ticks(31);
		Call(a, "StartBuilding", 0, 0, 0, 1);
		Ticks(1);
		got = UgHostKeepShared(player, &firstSize);
		if (got && firstSize <= sizeof first) memcpy(first, got, firstSize);
		Check(firstSize > 2000 && firstSize <= sizeof first, "saved: a player's shared values are kept (%u bytes)", (unsigned)firstSize);
		Check(!UgHostKeepShared(9, &firstSize) && !UgHostKeepShared(-1, &firstSize) && !UgHostKeepShared(10, &firstSize), "saved: a player without any keeps nothing");
		UgHostKeepShared(player, &firstSize);
		Ticks(31);
		Call(a, "StopBuilding", 0, 0, 0, 1);
		Ticks(1);
		Forget();
		Call(b, "RockUnit", 0, 0, 0, 1);
		Check(Logged("91 reads 1 nil nil 255"), "saved: they change");
		Forget();
		UgHostRestoreShared(player, first, firstSize);
		Call(b, "RockUnit", 0, 0, 0, 1);
		Call(foe, "RockUnit", 0, 0, 0, 1);
		Ticks(1);
		Check(Logged("91 reads 7 kept 1 255") && Logged("93 reads 3 nil nil nil") && !Logged(" shared "),
		      "saved: and come back as they were, a name of the unit's own among them, with no unit told and no other player's touched");
		Ticks(31);
		Forget();
		Call(a, "SetMaxReloadTime", 0, 0, 0, 1);
		Ticks(40);
		Check(Logged("names 1"), "saved: and the player has its 256 names again and no more: the one it had passes, a new one does not");
		Call(a, "StopBuilding", 0, 0, 0, 1);
		Ticks(1);
		Forget();
		UgHostRestoreShared(player, first, firstSize - 7);
		Call(b, "RockUnit", 0, 0, 0, 1);
		Check(Logged("shared values is not whole") && Logged("91 reads 1 nil nil 255"), "saved: values cut short are left out, and it is said");
		{   /* spoiled bytes: nothing but the values can be touched, and nothing crashes */
			static unsigned char bad[1 << 17];
			unsigned seed = 5, n;
			for (n = 0; n < 2000; n++)
			{
				memcpy(bad, first, firstSize);
				for (i = 0; i < 3; i++) { seed = seed * 1103515245u + 12345u; bad[5 + (seed >> 8) % (firstSize - 5)] = (unsigned char)(seed >> 24); }
				UgHostRestoreShared(player, bad, firstSize);
			}
			UgHostRestoreShared(player, first, firstSize);
			Forget();
			Call(b, "RockUnit", 0, 0, 0, 1);
			Check(Logged("91 reads 7 kept 1 255"), "saved: two thousand spoiled copies are survived");
		}
	}
}

static void Reader(void)
{
	const int kind = Kind("reader", 5);
	Fake *a = Make(kind, 5, 81);
	Forget();
	Call(a, "Create", 0, 0, 0, 1);
	Check(Logged("self 81 READER true Reader 900 false") && Logged("health 540 900 1 A unit nil nil nil"), "reader: self has its number, its name, whether its owner is here, its type's facts, and the fields of every unit");
	Check(Logged("player 2 Ada me ARM 3166448 true 400 1000 12.5 3"), "reader: its owner, as a widget is told of a player");
	Check(Logged("place 100 20 300 90 30 0 -15"), "reader: its place, its heading and its velocity");
	Check(Logged("order MOVE nil 640 12 480"), "reader: its order, with a point");
	Check(Logged("unit 9 9 PLANE Plane Bob 3 150 200 false nil 900 5 950") && Logged("hidden nil nil nil nil nil nil nil"), "reader: another unit by its number: the fields a widget sees, read as they are asked, and none of what only its player knows");
	Check(Logged("unseen true"), "reader: no unit for a number the owner does not see");
	Check(Logged("got 9000 5000 0 false"), "reader: Get takes a unit for its number, a number, nothing, and no table");
	Check(Logged("water 75 false true"), "reader: the sea's height, and the clock");
	Check(Logged("info PLANE Plane 200 true true true"), "reader: a unit type's facts by its name, and none for a name there is not");
	Check(Logged("fliers 1 PLANE"), "reader: the unit types that fit a filter");
	Check(Logged("sorted PLANE READER"), "reader: sorted as asked");
	Check(Logged("nomenus false"), "reader: what only the build menus tell is not there, and asking a filter for it is an error");
	Check(Logged("far 1030.77") && Logged("90"), "reader: DistanceTo and AngleTo, of a unit or a point");
	Check(Logged("players 4 true Bob enemy nil nil true false"), "reader: Game.Players and Game.Player; two values of one player are equal, and an enemy's economy is hidden");
	Check(Logged("written false") && Logged("unit.health is the game's: a script reads it, and keeps its own values under other names") && Logged("setter false") && Logged("self:SetOn changes it")
	      && Logged("theirs false") && Logged("clock false") && Logged("Game.time is the game's"), "reader: what the game tells cannot be written, and the error says what does it");
	Forget();
	Call(a, "Deactivate", 0, 0, 0, 1);
	Check(Times(": filter ") == 12 && Times(" false") >= 12 && Logged("known to widgets alone") && Logged("goes with near"), "reader: a filter that is none is an error (%d)", Times(": filter "));
	s_ordered = 2;
	s_mine = 0;
	Forget();
	Ticks(1);
	Call(a, "Activate", 0, 0, 0, 1);
	Check(Logged("order MOVE unit 9"), "reader: an order about a unit names it");
	Check(Logged("mine false"), "reader: self.mine follows the unit to its new owner");
	s_ordered = 0;
	Forget();
	Call(a, "Activate", 0, 0, 0, 1);
	Check(Logged("order none"), "reader: and no order is nothing");
	s_ordered = 1;
	s_mine = 1;
	Ticks(1);
	Forget();
	s_player[9] = s_player[12] = 2; s_type[9] = "plane"; s_type[12] = "tank";
	s_carrier[9] = 81; s_attachedAt[9] = 2;         /* the game sets an aircraft down on it, and a passenger */
	s_carrier[12] = 81; s_attachedAt[12] = 1;
	Ticks(1);
	Check(Logged("landed unit 9 barrel aircraft barrel 2 1") && Logged("landed unit 12 turret passenger turret 2 1"),
		"reader: UnitArrived for what the game set down on it, with its piece; carried units have a role and a hardpoint, and Game.Units finds them by it");
	Forget();
	Ticks(3);
	Check(!Logged("landed"), "reader: once");
	{
		static unsigned char bytes[1 << 14];
		size_t size = 0;
		const void *kept = UgHostKeep(a->script, &size);
		if (kept && size < sizeof bytes)
		{
			memcpy(bytes, kept, size);
			UgHostRestore(a->script, bytes, size);
		}
		Forget();
		Ticks(2);
		Check(kept && !Logged("landed") && !Logged("took off"), "reader: nor again out of a saved game");
	}
	s_carrier[9] = s_carrier[12] = 0;
	s_player[12] = 0;
	Ticks(1);
	Check(Logged("tookoff unit 9 barrel") && !Logged("tookoff unit 12"), "reader: UnitLeft when it is off, with the piece it was on");
	Check(Logged("gone unit 12 turret TANK"), "reader: and UnitLost for one that left the game there, with its type's name");
	s_player[9] = 0; s_type[9] = s_type[12] = NULL;
	Forget();
	Check((UgHostAsks(a->script) & UG_ASKS_CALLIN) && UgHostCallIn(a->script, 9) == 1 && UgHostCallIn(a->script, 12) == 0 && Logged("callin unit 9") && Logged("callin unit 12"),
		"reader: the game knows the script has CanCallIn, which says which aircraft comes");
	Check(UgHostCallIn(NULL, 9) == 0 && UgHostCallIn(a->script, 0) == 0, "reader: no unit, no aircraft: none is called in");
	Check(!Error("reader", ""), "reader: and the script made no error");
	Check(UgHostCallIn(a->script, 13) == 0 && Error("reader", "no room") == 1, "reader: an error in CanCallIn calls no aircraft in");
}

/* A unit's weapons: what a script reads of them, the names of the weapons past the third, and the
   two questions the game asks where it decides for the unit. */
static void Gunner(void)
{
	static const int targets[4] = { 9, 5, 12, 7 };
	const int kind = Kind("gunner", 5);
	Fake *a;
	s_weapons = 5;                              /* one more than the script describes */
	a = Make(kind, 5, 82);
	s_player[5] = s_player[9] = s_player[12] = s_player[13] = 3;
	s_seen[5] = s_seen[9] = s_seen[12] = 1;      /* and 13 out of sight */
	s_along[82] = 1000; s_along[12] = 1040; s_along[9] = 910; s_along[5] = 1300; s_along[13] = 1010;
	Forget();
	Call(a, "Create", 0, 0, 0, 1);
	Check(Logged("weapons 5 1 LASER ROCKET nil FLAK first fourth"), "gunner: each weapon the unit has is a table of the unit's, described by the script or not, with its number, its name and what the script put there");
	Check(Logged("info LASER A weapon 300 1.5 40 true false true true true"), "gunner: weapon.info is Game.WeaponInfo of its name, one table a weapon; none for a name the game has not or an empty slot");
	Check(Logged("target unit 9") && Logged("point 10 20 30") && Logged("none true"), "gunner: weapon.target is a unit, a point or nothing");
	Check(Logged("reload 0 1.5 0 true") && Logged("longest 1.5"), "gunner: weapon.reloadLeft in seconds, nothing for a slot without a weapon; and self.longestReload");
	Check(Logged("enemies 3 unit 12 unit 9 unit 5 2 false"), "gunner: Game.Units lists the enemies in sight nearest first, within a distance if one is given");
	Check(Logged("canhit false true"), "gunner: weapon:CanHit asks the game");
	Check(Logged("set true false the weapon cannot hit that unit now") && Logged("clear true"), "gunner: SetTarget takes a unit the weapon can hit, and ClearTarget takes it back");
	Check(s_prefer[4] == 0 && s_cleared[4] == 1, "gunner: and the game was told both");
	Check(Logged("canhit point true false") && Logged("set point true false the weapon cannot hit that point now") && s_spot[0] == 40 && s_spot[1] == 60.5,
		"gunner: CanHit and SetTarget take a point of the map too, by its x and z");
	Check(Logged("bad point false") && Logged("a point of the map is expected") && Logged("half point false"), "gunner: and a point that is none is an error");
	Check(Logged("stranger false") && Logged("list false") && Logged("number false") && Logged("call it on a weapon of the unit") && Logged("a unit is expected"),
		"gunner: a weapon's function is called on one of the unit's own weapons, with a unit where one is asked");
	Check(Logged("written false") && Logged("weapon:SetTarget changes it") && Logged("rename false"), "gunner: a weapon's fields are the game's");
	Check(UgHostAsks(a->script) == (UG_ASKS_FIRE | UG_ASKS_TARGET | UG_ASKS_AIM), "gunner: the game knows the script has CanFire, ChooseTarget and an Aim of its own");

	Forget();
	Call(a, "AimWeapon4", 100, 200, 0xE1, 1);
	Call(a, "AimSecondary", 0, 0, 0xE2, 1);
	Call(a, "FireWeapon4", 0, 0, 0, 1);
	Check(Logged("aim 4 FLAK fourth nil 0") && Answered(0xE1) == 1 && Logged("fire 4"), "gunner: AimWeapon4 and FireWeapon4 are the general Aim and Fire with the fourth weapon");
	Check(Logged("aim 2 ROCKET nil true 1.5"), "gunner: a table the script put in a weapon's place is a weapon too");
	Check(Query(a, "QueryWeapon4", 0, NULL) == 2 && Query(a, "AimFromWeapon4", 0, NULL) == 1 && Query(a, "QuerySecondary", 0, NULL) == 3,
		"gunner: QueryWeapon4 and AimFromWeapon4 ask FireFrom and AimFrom, whose answer can be a list that takes turns");
	Check(!Call(a, "AimWeapon17", 0, 0, 0, 1) && !Call(a, "AimWeapon3", 0, 0, 0, 1) && !Call(a, "AimWeapon4x", 0, 0, 0, 1), "gunner: and no other name of that form is a weapon's");

	Forget();
	Check(UgHostCanFire(a->script, 1) == 1 && UgHostCanFire(a->script, 4) == 0 && UgHostCanFire(a->script, 1) == 1 && UgHostCanFire(a->script, 1) == 1,
		"gunner: CanFire holds the shot with false, and with nothing else: not with no answer, not with an error");
	Check(Logged("canfire 1 1 LASER") && Logged("canfire 2 4 FLAK") && Error("gunner", "no answer") == 1, "gunner: it is given the weapon, and its error is the script's");
	Forget();
	Check(UgHostChoose(a->script, 1, targets, 3) == 9, "gunner: ChooseTarget takes the game's own choice");
	Check(Logged("choose 1 1 3 unit 9 unit 5 unit 12"), "gunner: it is given the weapon and the targets, the game's choice first");
	Check(UgHostChoose(a->script, 1, targets, 3) == 12, "gunner: or another of them");
	Check(UgHostChoose(a->script, 1, targets, 3) == 0 && UgHostChoose(a->script, 1, targets, 3) == 0, "gunner: or none, with nil or false");
	Check(UgHostChoose(a->script, 1, targets + 1, 2) == -1 && UgHostChoose(a->script, 1, targets, 3) == -1 && UgHostChoose(a->script, 1, targets, 3) == -1,
		"gunner: a unit that was not offered, a number and an error leave the game its choice");
	Check(Error("gunner", "ChooseTarget gives one of the targets") == 2 && Error("gunner", "no choice") == 1, "gunner: and each is said");
	Check(UgHostChoose(a->script, 1, targets, 0) == -1 && UgHostCanFire(a->script, 17) == 1 && UgHostCanFire(NULL, 1) == 1, "gunner: nothing to choose from, no such weapon, no unit: the game goes on");
	{
		static unsigned char bytes[1 << 14];
		size_t size = 0;
		const void *kept = UgHostKeep(a->script, &size);
		Fake *b = Make(kind, 5, 83);
		Call(b, "Create", 0, 0, 0, 1);
		Forget();
		if (kept && size < sizeof bytes)
		{
			memcpy(bytes, kept, size);
			UgHostRestore(b->script, bytes, size);
		}
		Ticks(1);
		Check(Logged("loaded 5 0 LASER fourth true 2 1.5"), "gunner: out of a saved game the weapons' tables are weapons again, with what the script kept in them");
	}
	s_mine = 0;
	s_stock = 0;
	Ticks(1);
	Forget();
	Call(a, "Activate", 0, 0, 0, 1);
	Check(Logged("empty true"), "gunner: a weapon with nothing in its stockpile is never loaded");
	s_stock = 2;
	Check(Logged("copy false another machine decides for this unit") && s_cleared[4] == 2, "gunner: on another machine's copy SetTarget and ClearTarget do nothing");
	s_mine = 1;
	s_weapons = 3;
	s_player[5] = s_player[9] = s_player[12] = s_player[13] = 0;
	Ticks(1);
}

static void Yard(void)
{
	const int kind = Kind("yardworker", 5);
	Fake *a = Make(kind, 5, 86);
	s_player[86] = 3; s_type[86] = "yard"; s_category[86] = "";
	Forget();
	Call(a, "Create", 0, 0, 0, 1);
	Check(Logged("free true true") && Logged("queue 2 TANK 3 PLANE 1"), "yard: nothing on a free piece, and self.queue is what the player queued");
	Check(Logged("build unit 40 TANK pad1 build 0 nil") && Logged("same true 1 1"), "yard: self:Build gives the unit: its type, its hardpoint, what it is there, how far it is");
	Check(Logged("taken false the piece is taken") && Logged("unknown false the unit does not build boat") && Logged("after false true"),
		"yard: a build the game refuses gives false and the reason, and a piece with a build on it is not free");
	Check(Logged("speed true false") && s_jobs[0].speed == 0.5 && Logged("0 to 1"), "yard: unit:SetBuildSpeed takes a part of the unit's speed, 0 to 1");
	Check(Logged("pause true") && s_jobs[0].paused, "yard: 0 is a pause");
	Call(a, "EndTransport", 0, 0, 0, 1);
	Check(Logged("on true") && !s_jobs[0].paused && s_jobs[0].speed == 1, "yard: and any other goes on");
	Check(UgHostAsks(a->script) == (UG_ASKS_BUILD | UG_ASKS_PLACE | UG_ASKS_DONE), "yard: the game knows units are built on its hardpoints, and that the script has ChooseHardpoint and UnitFinished");
	Check(UgHostHolds(a->script, 1) == UG_HOLDS_BUILD && UgHostHolds(a->script, 3) == UG_HOLDS_NOTHING && UgHostHolds(NULL, 1) == UG_HOLDS_NOTHING, "yard: and what each piece holds");
	Ticks(1);
	Check(Logged("started unit 40 TANK pad1 true 0"), "yard: UnitBegun comes with the unit and the hardpoint");
	s_jobs[0].left = 0.75;
	Forget();
	Call(a, "Activate", 0, 0, 0, 1);
	Check(Logged("progress 0.25"), "yard: unit.progress follows the game");
	JobEnds(40, 1);
	Ticks(1);
	Check(Logged("done unit 40 pad1 1 false this unit builds no such unit"), "yard: UnitFinished when the unit is; its build is over");
	Ticks(4);
	Check(Logged("release true false this unit does not carry it") && s_setDown == 1 && s_setDownAt[0] == -1, "yard: self:Detach sets the unit down under its piece, once");

	Forget();
	Check(UgHostHardpoint(a->script, "TANK") == 2, "yard: ChooseHardpoint gives a piece");
	Check(UgHostHardpoint(a->script, "PLANE") == -1 && UgHostHardpoint(a->script, "TANK") == -1 && UgHostHardpoint(a->script, "TANK") == -1 && UgHostHardpoint(a->script, "TANK") == -1,
		"yard: or none: with nil, with what is no piece, with an error, with false");
	Check(Logged("choose 1 TANK") && Logged("choose 2 PLANE") && Error("yardworker", "ChooseHardpoint gives the name of a hardpoint") == 1 && Error("yardworker", "no bay") == 1,
		"yard: it is given the type's name, and what is no piece and an error are said");
	Check(UgHostHardpoint(NULL, "TANK") == -1 && UgHostHardpoint(a->script, NULL) == -1, "yard: no unit, no name: none");
	Check(UgHostTakes(a->script, "Boat") && UgHostTakes(a->script, "anything") && !UgHostTakes(NULL, "tank"), "yard: a hardpoint that names no types takes any");

	Forget();
	Call(a, "Deactivate", 0, 0, 0, 1);
	Ticks(1);
	Check(Logged("second unit 41 PLANE") && Logged("started unit 41 PLANE pad2 false 0"), "yard: a second build, on the other piece");
	s_jobs[0].left = 0.5;
	Ticks(1);
	s_blocked = 1;
	Call(a, "StartMoving", 0, 0, 0, 1);
	s_blocked = 0;
	Call(a, "StartMoving", 0, 0, 0, 1);
	Check(Logged("point false no free ground there") && Logged("point true") && s_setDownAt[0] == 700 && s_setDownAt[1] == 900 && Logged("half false"),
		"yard: self:Detach at a point; the game's refusal is the reason; a point is two numbers");
	s_carrier[41] = 86;                         /* still on its piece for the game's cancel */
	Forget();
	Call(a, "StopMoving", 0, 0, 0, 1);
	Ticks(1);
	Check(Logged("cancel true false this unit does not carry it") && Logged("stopped unit 41 pad2 PLANE 0.5 nil"), "yard: self:Remove ends it, and UnitCancelled tells what it was and how far it came");
	Check(Logged("built 1 unit 40"), "yard: the units it built pass the filter builder = self");
	Forget();
	s_reuse = 1;
	Call(a, "RockUnit", 0, 0, 0, 1);
	s_reuse = 0;
	Ticks(1);
	Check(Logged("reused true pad2") && Logged("started unit 42 TANK pad2") && !Logged("stopped"), "yard: a build cancelled in the turn it began is told of to no one, and the next can have its number");
	Call(a, "RockUnit", 0, 0, 0, 1);
	Ticks(1);

	s_mine = 0;
	Ticks(1);
	Forget();
	StartJob(86, "tank", 1);
	Ticks(1);
	Call(a, "BeginTransport", 0, 0, 0, 1);
	Check(Logged("started unit 44 TANK pad1 false 0"), "yard: on another machine's copy the builds are told all the same");
	Check(Logged("copy false another machine decides for this unit") && Logged("copyspeed false another machine decides for this unit") && Logged("copyrelease false another machine decides for this unit"),
		"yard: and Build, SetBuildSpeed and Detach do nothing there");
	JobEnds(42, 0);
	s_mine = 1;
	Ticks(1);
}

/* Hardpoints: pieces that take extensions, which stay on them. */
static void Hull(void)
{
	const int kind = Kind("hullworker", 5), freeKind = Kind("hullfreeworker", 5), turretKind = Kind("hullturret", 5);
	const int tank = (s_nextBuilt & 1) ? s_nextBuilt + 1 : s_nextBuilt;     /* the number the next tank gets */
	Fake *a = Make(kind, 5, 87), *b = Make(freeKind, 5, 88), *t = Make(turretKind, 5, tank);
	char line[128];
	int removed;
	s_player[87] = s_player[88] = 3; s_type[87] = s_type[88] = "hull"; s_category[87] = s_category[88] = "";
	Check(kind > 0 && UgHostKindRuns(kind) && UgHostKindRuns(freeKind), "hull: a file with script.hardpoints loads, given in the table of Game.UnitScript or set after");
	Check(UgHostAsks(a->script) == (UG_ASKS_HARD | UG_ASKS_BUILD | UG_ASKS_PLACE | UG_ASKS_DONE) && UgHostAsks(b->script) == (UG_ASKS_HARD | UG_ASKS_BUILD | UG_ASKS_DONE), "hull: the game knows the script has hardpoints, and ChooseHardpoint");
	Check(UgHostHolds(a->script, 1) == UG_HOLDS_EXTENSION && UgHostHolds(a->script, 2) == UG_HOLDS_EXTENSION && UgHostHolds(a->script, 4) == UG_HOLDS_EXTENSION && !UgHostHolds(a->script, 0) && !UgHostHolds(a->script, 3) && !UgHostHolds(a->script, -1)
	      && UgHostFights(a->script, 1) && !UgHostFights(a->script, 0),
		"hull: and which pieces they are");
	Check(UgHostTakes(a->script, "TANK") && UgHostTakes(a->script, "plane") && !UgHostTakes(a->script, "boat") && !UgHostTakes(NULL, "tank"),
		"hull: and which types they take, in capitals or not");
	Check(UgHostHardpointPiece(a->script, 0) == 1 && UgHostHardpointPiece(a->script, 1) == 2 && UgHostHardpointPiece(a->script, 2) == 4
	      && UgHostHardpointPiece(a->script, 3) == -1 && UgHostHardpointPiece(a->script, -1) == -1 && UgHostHardpointPiece(NULL, 0) == -1,
		"hull: the game is given their pieces one by one, in the order of the model's pieces, and none past the last");
	Check(UgHostKindAsks(kind) == UgHostAsks(a->script) && !UgHostKindAsks(0), "hull: and what the script of a kind has, before a unit of it is there");
	Forget();
	Call(t, "Create", 0, 0, 0, 1);
	Check(Logged("turret host nil"), "hull: a unit that stands free has no host");
	Forget();
	Call(a, "Create", 0, 0, 0, 1);
	Check(Logged("none 0 true true") && Logged("bad false") && Logged("badpiece false") && Logged("names nothing there that units are built on") && Logged("badname false"),
		"hull: nothing on a hardpoint at first; to build on what is no hardpoint is an error, and so is a piece the unit has not");
	Check(Logged("refused false the hardpoint pad1 takes no tank") && Logged("nowhere false no hardpoint of the unit takes a boat"), "hull: a hardpoint refuses a type it does not take");
	sprintf(line, "unit unit %d pad2 extension 0 true nil", tank);
	Check(Logged(line), "hull: Build starts one on the first free hardpoint that takes it, and the unit names it");
	Check(Logged("under true true nil"), "hull: UnitOn gives it while it is under construction, with no weapons to give");
	Check(Logged("taken false the piece is taken"), "hull: the game's refusal is the reason");
	Ticks(1);
	Check(Logged("begun pad2") && !Logged("built pad2") && !Logged("mounted"), "hull: nothing is told of an extension before it is finished");
	Forget();
	JobEnds(tank, 1);
	Ticks(2);
	sprintf(line, "built pad2 unit %d extension 1 true", tank);
	Check(Logged(line), "hull: UnitFinished comes with the unit and the hardpoint's name");
	Check(Logged("detach false it is an extension: Remove takes it off") && Logged("detachat false it is an extension: Remove takes it off") && s_carrier[tank] == 87,
		"hull: Detach leaves an extension where it is");
	sprintf(line, "mounted unit 87 pad2 unit 87 pad2 extension");
	Check(Logged(line), "hull: the extension's own script gets Mounted with its host and hardpoint, which its own fields give it too");
	Check(Logged("weapons LASER true") && s_prefer[1] == 9, "hull: the host reads a Lua extension's weapons and sets a target of one");
	Ticks(1);
	Check(Logged("heard hello unit ") && Logged(" pad2"), "hull: host and extension send each other messages");

	/* the questions the game asks for the player's queue */
	Forget();
	Check(UgHostHardpoint(a->script, "tank") == 4 && UgHostHardpoint(a->script, "plane") == 4, "hull: ChooseHardpoint gives a hardpoint by its name or its piece");
	Check(UgHostHardpoint(a->script, "tank") == -1 && UgHostHardpoint(a->script, "tank") == -1 && UgHostHardpoint(a->script, "tank") == -1
	      && UgHostHardpoint(a->script, "tank") == -1 && UgHostHardpoint(a->script, "tank") == -1,
		"hull: or none: with nil, with one that takes no such type, with what is no hardpoint, with an error, with false");
	Check(Logged("choose 1 tank") && Logged("choose 2 plane") && Error("hullworker", "ChooseHardpoint gives the name of a hardpoint that takes the unit") == 2 && Error("hullworker", "no place") == 1,
		"hull: it is given the type's name, and the two wrong answers and the error are said");
	Check(UgHostHardpoint(b->script, "tank") == 2 && UgHostHardpoint(b->script, "plane") == 1, "hull: without ChooseHardpoint, the first hardpoint of the model that takes the type");
	s_carrier[50] = 88; s_attachedAt[50] = 2; s_player[50] = 3; s_finished[50] = 1;     /* a passenger on pad2 */
	Check(UgHostHardpoint(b->script, "tank") == 4, "hull: and is free");
	s_carrier[51] = 88; s_attachedAt[51] = 4; s_player[51] = 3; s_finished[51] = 1;
	Check(UgHostHardpoint(b->script, "tank") == -1 && UgHostHardpoint(NULL, "tank") == -1 && UgHostHardpoint(b->script, NULL) == -1, "hull: none when all are taken; no unit, no name: none");
	Forget();
	Ticks(1);
	Check(!Logged("freebuilt"), "hull: a unit on a hardpoint that the unit did not build there is no extension");
	s_carrier[50] = s_carrier[51] = 0; s_player[50] = s_player[51] = 0;

	/* taking it off */
	removed = s_removed;
	Forget();
	Call(a, "Activate", 0, 0, 0, 1);
	Check(Logged("remove true") && Logged("again false this unit does not carry it") && s_removed == removed + 1, "hull: Remove takes it out of the game, once");
	Ticks(1);
	Check(Logged("lost pad2 TANK"), "hull: UnitLost comes with the hardpoint and the unit, which still has its type's name");

	/* out of a saved game: what is on the hardpoints is found again, and told to no one */
	{
		static unsigned char bytes[1 << 14];
		size_t size = 0;
		const void *kept = UgHostKeep(b->script, &size);
		const int id = StartJob(88, "plane", 1);
		JobEnds(id, 1);
		if (kept && size < sizeof bytes)
		{
			memcpy(bytes, kept, size);
			UgHostRestore(b->script, bytes, size);
		}
		Forget();
		Ticks(2);
		Check(!Logged("freebuilt"), "hull: out of a saved game the extensions are there, and UnitFinished does not come again");
		s_carrier[id] = 0; s_player[id] = 0;
		Ticks(1);
		Check(Logged("freelost pad1 PLANE") && Logged(" nil 1"), "hull: one of them that goes is told");
	}

	s_mine = 0;
	Ticks(1);
	Forget();
	Call(a, "Deactivate", 0, 0, 0, 1);
	Check(Logged("copy false another machine decides for this unit") && Logged("copyremove false another machine decides for this unit"), "hull: on another machine's copy Build and Remove do nothing");
	{
		const int id = StartJob(87, "plane", 4);
		JobEnds(id, 1);
		Forget();
		Ticks(1);
		sprintf(line, "built link unit %d extension 1 true", id);
		Check(Logged(line), "hull: and the copy is told of an extension all the same");
		s_carrier[id] = 88;
		Forget();
		Ticks(1);
		Check(!Logged("lost link"), "hull: and not that it lost one which is on another unit now, before it hears that it became that unit");
		s_carrier[id] = 0; s_player[id] = 0;
	}
	s_mine = 1;
	Ticks(1);
}

/* The settings of a hardpoint: hit by itself or not, a health bar or not. */
static void HullSet(void)
{
	const int kind = Kind("hullsetworker", 5);
	Fake *a = Make(kind, 5, 89), *copy = Make(kind, 5, 86);
	static unsigned char bytes[1 << 12];
	size_t size = 0, i;
	const void *kept;
	int id, on, k;
	s_player[89] = s_player[86] = 3; s_type[89] = s_type[86] = "hull"; s_category[89] = s_category[86] = "";
	Check(kind > 0 && UgHostKindRuns(kind) && UgHostTargetable(a->script, 1, 40) && !UgHostTargetable(a->script, 2, 40) && !UgHostTargetable(a->script, 4, 40),
		"hullset: script.hardpoints says which are targetable, and the others are not");
	Check(!UgHostTargetable(a->script, 0, 40) && !UgHostTargetable(a->script, -1, 40) && !UgHostTargetable(NULL, 1, 40), "hullset: no other piece is, and no unit is none");
	Check(UgHostTakes(a->script, "tank") && !UgHostTakes(a->script, "targetable"), "hullset: a setting is no unit type");

	/* the bar, as soon as something is on the hardpoint */
	Ticks(1);                               /* the other tests' units have their say first */
	s_bar = -1; s_barOf = 0;
	Ticks(1);
	Check(s_bar == -1, "hullset: an empty hardpoint shows and hides nothing");
	id = StartJob(89, "tank", 1);
	Ticks(1);
	Check(s_bar == 0 && s_barOf == id, "hullset: healthBar = false hides the bar of what is on it, already under construction");
	s_bar = -1;
	Ticks(3);
	Check(s_bar == -1, "hullset: once, so that the extension's own SetHealthBar holds after it");
	on = id;
	id = StartJob(89, "tank", 4);
	Ticks(1);
	Check(s_bar == -1, "hullset: a hardpoint that says nothing leaves it as it is");

	/* changed in play, here and on another machine */
	Forget();
	s_sentCount = 0;
	Call(a, "Activate", 0, 0, 0, 1);
	Check(Logged("on true true") && Logged("off true") && UgHostTargetable(a->script, 4, id) && !UgHostTargetable(a->script, 1, on) && !UgHostTargetable(a->script, 2, 40)
	      && UgHostTargetable(a->script, 1, 40) && !UgHostTargetable(a->script, 4, 40), "hullset: SetTargetable and SetHealthBar change it for that unit, and not for the next on the hardpoint");
	Check(s_bar == 0 && s_barOf == id, "hullset: and the bar of what is there, at once");
	Check(s_sentCount == 3, "hullset: the other machines are told");
	for (k = 0; k < 3; k++)
	{   /* the same, from a unit of another machine: 86 in the place of 89 */
		unsigned char other[UG_MESSAGE];
		memcpy(other, s_sent[k], (size_t)s_sentSize[k]);
		other[1] = 86; other[2] = 0;
		for (i = 0; i < (size_t)s_sentSize[k]; i++) UgHostReceive(other, i);
		Check(k || !UgHostTargetable(copy->script, 4, id), "hullset: a message cut short changes nothing");
		UgHostReceive(other, (size_t)s_sentSize[k]);
		other[3] = 200; other[4] = 0;
		UgHostReceive(other, (size_t)s_sentSize[k]);           /* no such unit */
	}
	Check(UgHostTargetable(copy->script, 4, id) && !UgHostTargetable(copy->script, 1, on) && !UgHostTargetable(copy->script, 2, 40), "hullset: and have the same settings then");
	Ticks(1);
	Check(UgHostTargetable(copy->script, 4, id), "hullset: also when they come before the unit is known to be there");
	Ticks(70);
	Check(!UgHostTargetable(copy->script, 4, id) && UgHostTargetable(a->script, 4, id), "hullset: what is said of a unit that is not this one's is forgotten after a while");

	/* a saved game */
	kept = UgHostKeep(a->script, &size);
	Check(kept && size < sizeof bytes, "hullset: the unit is kept");
	if (kept && size < sizeof bytes)
	{
		Fake *b = Make(kind, 5, 85);
		memcpy(bytes, kept, size);
		s_player[85] = 3; s_type[85] = "hull"; s_category[85] = "";
		for (i = 0; i < size; i++) UgHostRestore(b->script, bytes, i);
		Check(UgHostTargetable(b->script, 1, on) && !UgHostTargetable(b->script, 4, id), "hullset: a save cut short leaves the file's settings");
		UgHostRestore(b->script, bytes, size);
		Check(!UgHostTargetable(b->script, 1, on) && UgHostTargetable(b->script, 4, id), "hullset: a saved game has the changed ones");
	}

	Forget();
	Call(a, "StartMoving", 0, 0, 0, 1);
	Check(Logged("value false") && Logged("boolean expected") && Logged("whom false") && Logged("call it on the unit") && Logged("stranger false it is not on this unit, nor a drone of its"),
		"hullset: a wrong value is an error, and a unit that is not this one's is refused");
	Check(Logged("often false a unit sends ten times a second"), "hullset: it is one of the unit's ten sends a second");
	Ticks(31);
	s_mine = 0;
	Ticks(1);
	Forget();
	Call(a, "Deactivate", 0, 0, 0, 1);
	Check(Logged("copy false another machine decides for this unit"), "hullset: on another machine's copy it does nothing");
	s_mine = 1;
	s_bar = -1;
	s_carrier[on] = 0; s_player[on] = 0;
	s_carrier[id] = 0;
	Ticks(1);
	Check(s_bar == -1, "hullset: a bar the script hid stays hidden when the unit is off");
	s_player[id] = 0;

	/* where a unit sets another down, told to the other machines */
	{
		unsigned char said[UG_PLACED];
		const int at[3] = { 100 << 16, -5, 0x12345678 };
		Check(UgHostPlaced(a->script, 0x1234, at, said) == UG_PLACED && UgHostSender(said, sizeof said) == 89, "hullset: a unit tells where it sets another down");
		s_placedBy = s_placed = 0;
		UgHostReceive(said, sizeof said - 1);
		Check(!s_placed, "hullset: not in a message cut short");
		UgHostReceive(said, sizeof said);
		Check(s_placedBy == 89 && s_placed == 0x1234 && !memcmp(s_placedAt, at, sizeof at), "hullset: which arrives as it was sent");
	}

	/* what a unit builds on a piece, told to the other machines */
	{
		unsigned char said[UG_BEGUN];
		Check(UgHostBegun(a->script, 0x1234, said) == UG_BEGUN && UgHostSender(said, sizeof said) == 89, "hullset: a unit tells of what it begins");
		s_begunBy = s_begun = 0;
		UgHostReceive(said, sizeof said - 1);
		Check(!s_begun, "hullset: not in a message cut short");
		UgHostReceive(said, sizeof said);
		Check(s_begunBy == 89 && s_begun == 0x1234, "hullset: and the game hears of it");
	}
	Ticks(1);
}

/* Movement: what a script knows and sets of how its unit moves, and a unit put in another's place. */
static void Mover(void)
{
	const int kind = Kind("mover", 5), boatKind = Kind("moverboat", 5);
	Fake *a, *b = Make(boatKind, 5, 89);
	UgGoal goal = { 640, 480, 1, 90, 60 };
	double heading = -1, speed = -1;
	const int ordered = s_ordered;
	s_ordered = 0;
	a = Make(kind, 5, 90);
	s_player[90] = 3; s_type[90] = "mover"; s_category[90] = "";
	Check(UgHostAsks(a->script) == UG_ASKS_STEER && UgHostAsks(b->script) == 0, "mover: the game knows the script has Steer");
	Forget();
	Call(a, "Create", 0, 0, 0, 1);
	Check(Logged("layer ground"), "mover: self.layer of a unit on the ground");
	s_layer = UG_LAYER_AIR;
	Forget();
	Call(a, "Activate", 0, 0, 0, 1);
	Check(Logged("layer air"), "mover: in the air");
	s_layer = UG_LAYER_CARRIED;
	Forget();
	Call(a, "Activate", 0, 0, 0, 1);
	Check(Logged("layer carried"), "mover: carried");
	Check(Logged("limits true true false the unit is no aircraft") && s_limits[UG_LIMIT_SPEED] == -1 && s_limits[UG_LIMIT_TURN] == 0.25,
		"mover: SetSpeedLimit and SetTurnLimit take a part of the unit file's, and the game's refusal is the reason");
	Check(Logged("lifted true"), "mover: with nothing, the limit is lifted");
	Check(Logged("bar true true") && s_bar == 1 && Logged("bar of what false") && Logged("boolean expected"),
		"mover: SetHealthBar hides and shows the bar, and takes true or false only");
	Check(Logged("over false") && Logged("0 to 1") && Logged("under false") && Logged("text false"), "mover: a part is a number from 0 to 1");
	Check(Logged("goto true") && s_goTo[0] == 700 && s_goTo[1] == 900 && Logged("halt true") && s_moved == UG_MOVE_HALT + 1, "mover: GoTo and Halt");
	Check(Logged("nowhere false") && Logged("a point of the map is expected"), "mover: GoTo takes a point of the map");
	Check(Logged("land false the unit is carried") && Logged("takeoff false the unit is carried"), "mover: Land and TakeOff give the game's refusal");
	s_layer = UG_LAYER_GROUND;
	{   /* the engine moves the copies on the other machines too: they are told the limits, at the unit's tick */
		double v[3] = { 0, 0, 0 };
		s_sentCount = 0;
		Ticks(1);
		Check(LimitsSent() == 1 && s_limitWire[1] == 90 && (memcpy(v, s_limitWire + 3, sizeof v), v[0] == -1 && v[1] == 0.25 && v[2] == -1),
			"mover: the copies are told the limits the call left (%g, %g, %g)", v[0], v[1], v[2]);
		s_sentCount = 0;
		Ticks(30);
		Check(LimitsSent() == 1, "mover: and once more in the next second while they stay (%d)", LimitsSent());
		Ticks(3);                               /* clear of that one: a change waits three ticks after any */
		s_sentCount = 0;
		Call(a, "StopMoving", 0, 0, 0, 1);      /* 0.5 */
		Ticks(1);
		Check(LimitsSent() == 1 && (memcpy(v, s_limitWire + 3, sizeof v), v[0] == 0.5), "mover: a change goes at the next tick (%g)", v[0]);
		s_sentCount = 0;
		Call(a, "StopMoving", 0, 0, 0, 1);      /* 0.6, a tick later */
		Ticks(2);
		Check(LimitsSent() == 0, "mover: but not twice within three ticks");
		Ticks(1);
		Check(LimitsSent() == 1 && (memcpy(v, s_limitWire + 3, sizeof v), v[0] == 0.6), "mover: and the last value follows at the third (%g)", v[0]);
		s_sentCount = 0;
		Ticks(300);
		Check(LimitsSent() == 10 && (memcpy(v, s_limitWire + 3, sizeof v), v[0] == 0.6 && v[1] == 0.25),
			"mover: then the same limits again each second, for a copy that missed them (%d: %g, %g)", LimitsSent(), v[0], v[1]);
		Call(a, "StopMoving", 0, 0, 0, 1);      /* none */
		s_sentCount = 0;
		Ticks(3);
		Check(LimitsSent() == 1 && (memcpy(v, s_limitWire + 3, sizeof v), v[0] == -1), "mover: a limit lifted goes too (%g)", v[0]);
		s_sentCount = 0;
		Ticks(300);
		Check(LimitsSent() == 10, "mover: and again each second while another limit holds the unit (%d)", LimitsSent());
		Call(a, "StopMoving", 0, 0, 0, 1);      /* none, and a turn limit of 1 */
		s_sentCount = 0;
		Ticks(300);
		Check(LimitsSent() == 4 && (memcpy(v, s_limitWire + 3, sizeof v), v[0] == -1 && v[1] == 1),
			"mover: once none holds it they go four times, and no more (%d: %g, %g)", LimitsSent(), v[0], v[1]);
		s_limits[UG_LIMIT_TURN] = 0.9;
		UgHostReceive(s_limitWire, sizeof s_limitWire);
		Check(s_limits[UG_LIMIT_TURN] == 0.9, "mover: the owner's machine takes none back");
		s_limits[UG_LIMIT_TURN] = 0.25;
	}

	/* Steer: the heading and the speed, either, or neither */
	Forget();
	Check(UgHostSteer(a->script, &goal, &heading, &speed) == (UG_STEERS_HEADING | UG_STEERS_SPEED) && heading == 45 && speed == 30,
		"mover: Steer answers a heading and a speed (%g, %g)", heading, speed);
	Check(Logged("steer 1 640 480 true 90 60"), "mover: and is given the path's next point, whether it is the last, and what the game would do");
	heading = speed = -1;
	Check(UgHostSteer(a->script, &goal, &heading, &speed) == UG_STEERS_SPEED && heading == -1 && speed == 0, "mover: or the speed alone");
	Check(UgHostSteer(a->script, &goal, &heading, &speed) == 0, "mover: or nothing: the game's own");
	Check(UgHostSteer(a->script, &goal, &heading, &speed) == 0 && Error("mover", "Steer gives a heading in degrees and a speed") == 1, "mover: what is no number is said, and is the game's own");
	Check(UgHostSteer(a->script, &goal, &heading, &speed) == 0 && Error("mover", "no way") == 1, "mover: and so is an error");
	Check(UgHostSteer(b->script, &goal, &heading, &speed) == 0 && UgHostSteer(NULL, &goal, &heading, &speed) == 0, "mover: a script without Steer, and no unit, are not asked");

	/* OrderChanged: each change of the order, on the machine that decides */
	Forget();
	Ticks(2);
	Check(!Logged("order "), "mover: the order a unit starts with is told to no one");
	s_ordered = 1;
	Ticks(1);
	Check(Logged("order MOVE nil 640 480"), "mover: OrderChanged comes with the new order");
	Forget();
	Ticks(2);
	Check(!Logged("order "), "mover: once");
	s_ordered = 2;
	Ticks(1);
	Check(Logged("order MOVE unit 9 640 480"), "mover: an order about another unit is a change");
	s_ordered = 3;
	Ticks(1);
	Check(Logged("order STANDBY nil nil nil"), "mover: one without a place has no point");
	s_ordered = 0;
	Ticks(1);
	Check(Logged("order none"), "mover: and so is having none");
	s_mine = 0;
	s_ordered = 1;
	Forget();
	Ticks(2);
	Check(!Logged("order "), "mover: another machine's copy is told of no order");
	{   /* the owner's limits arrive at the copy */
		double v[3] = { 0.75, 0.5, -1 };
		unsigned char w[sizeof s_limitWire];
		memcpy(w, s_limitWire, sizeof w);
		memcpy(w + 3, v, sizeof v);
		s_limits[UG_LIMIT_SPEED] = s_limits[UG_LIMIT_TURN] = s_limits[UG_LIMIT_ALTITUDE] = -1;
		UgHostReceive(w, sizeof w - 1);
		Check(s_limits[UG_LIMIT_SPEED] == -1, "mover: limits cut short change nothing");
		UgHostReceive(w, sizeof w);
		Check(s_limits[UG_LIMIT_SPEED] == 0.75 && s_limits[UG_LIMIT_TURN] == 0.5 && s_limits[UG_LIMIT_ALTITUDE] == -1,
			"mover: a copy is held by its owner's limits (%g, %g, %g)", s_limits[0], s_limits[1], s_limits[2]);
		v[0] = 2;
		memcpy(w + 3, v, sizeof v);
		s_limits[UG_LIMIT_SPEED] = -1;
		UgHostReceive(w, sizeof w);
		Check(s_limits[UG_LIMIT_SPEED] == -1, "mover: and a limit out of its range changes nothing");
		s_sentCount = 0;
		Ticks(4);
		Check(LimitsSent() == 0, "mover: a copy sends none");
	}

	/* Become */
	Call(a, "Deactivate", 0, 0, 0, 1);
	Check(Logged("copy false another machine decides for this unit") && Logged("copylimit false another machine decides for this unit")
	      && Logged("copygoto false another machine decides for this unit") && !s_becameCount, "mover: on another machine's copy the limits, GoTo and Become do nothing");
	s_mine = 1;
	s_ordered = 0;
	Ticks(1);
	Forget();
	Call(a, "StartMoving", 0, 0, 0, 1);
	Check(Logged("unknown false there is no unit named plane"), "mover: Become gives the game's refusal");
	Check(Logged("became unit 89") && s_becameCount == 1, "mover: Become gives the unit that took the place");
	Check(Logged("toomany false") && Logged("up to 8 values"), "mover: it carries up to 8 values");
	Ticks(2);
	Check(Logged("boat became unit 90 7 deck true"), "mover: the new unit's script gets Became, with the unit it replaced and the values");
	{
		static const unsigned char became[] = { 3, 89, 0, 90, 0, 44, 1, 0 };     /* as host.c's M_BECAME: the new unit, the one before it, its health, no values */
		s_mine = 0;
		Ticks(1);
		UgHostReceive(became, sizeof became);
		Check(s_tookFrom == 90 && s_tookTo == 89 && s_tookHealth == 300, "mover: and on another machine the message hands on what the unit built (%d to %d)", s_tookFrom, s_tookTo);
		{
			static const unsigned char plain[] = { 3, 77, 0, 90, 0, 44, 1, 0 };
			UgHostReceive(plain, sizeof plain);
			Check(s_tookTo == 77, "mover: also for a unit that has no Lua script");
		}
		s_mine = 1;
		Ticks(1);
	}
	s_player[89] = 0;
	s_ordered = ordered;
	Ticks(1);
}

/* Drones: what script.drones and script.repairPads say, the orders as the game gets them, what the
   script is told, and the unit's menu. */
static void Drones(void)
{
	const int kind = Kind("mothershipworker", 5);
	Fake *a = Make(kind, 5, 89);
	UgMenuValue v = { 0 };
	char line[64];
	int i, n = 0, id;
	s_player[89] = 3; s_type[89] = "hull"; s_category[89] = "";
	Check(kind > 0 && UgHostKindRuns(kind), "drones: the mothership's script loads");
	Check(UgHostDroneType(a->script, "TANK") && UgHostDroneType(a->script, "boat") && !UgHostDroneType(a->script, "plane") && !UgHostDroneType(a->script, NULL) && !UgHostDroneType(NULL, "tank"),
		"drones: a hardpoint that holds drones names the types, in any case");
	Check(UgHostDroneRange(a->script, "tank") == 300 && UgHostDronesStay(a->script, "boat") == 1 && UgHostDroneRange(a->script, "plane") == -1 && UgHostHolds(a->script, 1) == UG_HOLDS_DRONE, "drones: its range and what becomes of orphans");
	Check(UgHostRepairs(a->script, 1, NULL) == UG_REPAIRS_DRONES && UgHostRepairs(a->script, 2, NULL) == UG_REPAIRS_AIRCRAFT && UgHostRepairs(a->script, 4, NULL) == (UG_REPAIRS_DRONES | UG_REPAIRS_AIRCRAFT)
	      && !UgHostRepairs(a->script, 0, NULL) && !UgHostRepairs(a->script, -1, NULL) && !UgHostRepairs(a->script, 500, NULL) && !UgHostRepairs(NULL, 1, NULL)
	      && UgHostRepairs(a->script, 1, "tank") && !UgHostRepairs(a->script, 1, "plane") && UgHostRepairs(a->script, 4, "plane"), "drones: which pads repair what");
	id = StartJob(89, "tank", 1);
	s_mother[id] = 89;
	s_type[id] = "tank";
	Forget();
	Call(a, "Activate", 0, 0, 0, 1);
	Check(Logged("drones 1 1 0") && Logged("drone drone true pad1"), "drones: Game.Units finds them by their role, all or of some types");
	Check(Logged("T goto") && Logged("go true") && Logged("attack true") && Logged("T strike") && Logged("strike true") && Logged("T guard") && Logged("guard true") && Logged("patrol true")
	      && Logged("dock true") && Logged("halt true") && Logged("repair true") && Logged("T reclaim") && Logged("reclaim true") && Logged("T keep") && Logged("keep true"), "drones: each order reaches the game");
	Check(Logged("own true") && s_taskOf == 0 && s_task.what == UG_TASK_PATROL && s_task.count == 1 && s_task.points[0][0] == 7 && s_task.points[0][1] == 8, "drones: self:Patrol is the unit's own");
	Check(Logged("layer air Moving") && Logged("mother nil"), "drones: a drone's layer and order, and no host of her own");
	Forget();
	Call(a, "Deactivate", 0, 0, 0, 1);
	Check(Logged("far false out of the drones' range"), "drones: the game's no and its reason");
	Forget();
	Call(a, "StartMoving", 0, 0, 0, 1);
	Check(Logged("point false") && Logged("minus false") && Logged("none false") && Logged("many false") && Logged("shape false") && Logged("whom false") && Logged("dot false") && Logged("wing false") && Logged("written false") && Logged("kept false"),
		"drones: wrong arguments are errors, and nothing is written in a drone");
	Forget();
	UgHostDrone(a->script, UG_DRONE_IDLE, id, -1, "tank");
	UgHostDrone(a->script, UG_DRONE_REPAIRED, id, 2, "tank");
	UgHostDrone(a->script, UG_DRONE_LOST, id, 1, "tank");
	UgHostDrone(a->script, 99, id, -1, "tank");
	UgHostDrone(NULL, UG_DRONE_IDLE, id, -1, "tank");
	Check(Logged("idle") && Logged("repaired") && Logged("pad2") && Logged("lost") && Logged(" TANK pad1"), "drones: the script is told of each");
	{   /* and the other machines' copies of a lost one alone */
		unsigned char said[UG_MESSAGE];
		int size = 0, lost = 0;
		for (i = 0; i < s_sentCount; i++)
			if (s_sent[i][0] == 8) { lost++; size = s_sentSize[i]; memcpy(said, s_sent[i], (size_t)size); }
		Check(lost == 1 && UgHostSender(said, (size_t)size) == 89, "drones: the other machines are told of the lost one and of no other (%d)", lost);
		s_mine = 0;
		Ticks(1);
		Forget();
		UgHostReceive(said, (size_t)size - 1);
		Ticks(2);
		Check(!Logged("lost"), "drones: not by a message cut short");
		UgHostReceive(said, (size_t)size);
		Ticks(2);
		Check(Logged("lost") && Logged(" TANK pad1"), "drones: whose script hears UnitLost too, with the type and the hardpoint");
		s_sentCount = 0;
		UgHostDrone(a->script, UG_DRONE_LOST, id, 1, "tank");
		Check(!s_sentCount, "drones: a copy sends none");
		s_mine = 1;
		Ticks(1);
		Forget();
		UgHostReceive(said, (size_t)size);
		Ticks(2);
		Check(!Logged("lost"), "drones: and the owner's takes none");
	}

	/* finished, it leaves its dock and comes back */
	Forget();
	Ticks(1);
	JobEnds(id, 1);
	Ticks(1);
	Check(!Logged("docked") && !Logged("left"), "drones: one that is finished where it was begun has not arrived there");
	s_carrier[id] = 0;
	Ticks(1);
	sprintf(line, "left %d pad1", id);
	Check(Logged(line), "drones: UnitLeft when it takes off");
	s_carrier[id] = 89;
	Ticks(1);
	sprintf(line, "docked %d pad1", id);
	Check(Logged(line) && !Logged("lost"), "drones: UnitArrived when it docks");

	/* the menu */
	Check(!UgHostMenuValue(a->script, 0, &v) && !UgHostMenuValue(NULL, 0, &v), "drones: a menu starts empty");
	Forget();
	Call(a, "StopMoving", 0, 0, 0, 1);
	Check(Logged("set true true true") && Logged("again true true") && Logged("long false") && Logged("text false") && Logged("sort false") && Logged("nan false") && Logged("read 12 nil busy false"), "drones: SetMenu, what it takes, and self.menu");
	Check(UgHostMenuValue(a->script, 0, &v) && !strcmp(v.name, "aa") && v.is == LC_VALUE_NUMBER && v.number == 12, "drones: a value set again keeps its place");
	Check(UgHostMenuValue(a->script, 1, &v) && !strcmp(v.name, "state") && v.is == LC_VALUE_TEXT && !strcmp(v.text, "busy") && !UgHostMenuValue(a->script, 2, &v), "drones: nil takes one away");
	Call(a, "MoveRate1", 0, 0, 0, 1);
	for (i = 0; UgHostMenuValue(a->script, i, &v); i++) n++;
	Check(n == UG_MENU && Logged("full false"), "drones: 64 values and no more (%d)", n);
	Forget();
	memset(&v, 0, sizeof v);
	strcpy(v.name, "rebuild");
	v.is = LC_VALUE_TRUE;
	Check(UgHostMenuPress(a->script, &v) && Logged("menu rebuild boolean true 3 true"), "drones: script:Message is told what the player did, and who it was");
	v.is = LC_VALUE_NUMBER; v.number = 7;
	Check(UgHostMenuPress(a->script, &v) && Logged("menu rebuild number 7"), "drones: with a number too");
	s_mine = 0;
	Ticks(1);
	Check(!UgHostMenuPress(a->script, &v), "drones: another machine's unit has no menu here");
	s_mine = 1;
	Ticks(1);
	s_carrier[id] = 0; s_player[id] = 0; s_mother[id] = 0; s_type[id] = NULL; s_player[89] = 0;
	Ticks(1);
}

static void Broken(void)
{
	static const struct { const char *name, *why; } files[] = {
		{ "syntax", "scripts/syntax.lua:2:" }, { "nopiece", "has no piece \"wing\"" }, { "silent", "never called Game.UnitScript" },
		{ "twice", "once in a file" }, { "loadloop", "ran too long" },
		{ "formtextworker", "script.forms is a table" }, { "formunitworker", "sea needs unit" }, { "formsecondsworker", "sea: seconds is a number, 0 to 60" },
		{ "formnameworker", "sea has the settings unit and seconds, and no speed" }, { "formtwiceworker", "are the same unit" }, { "formlistworker", "a key is a form's name" },
		{ "hullwingworker", "has no piece \"wing\"" }, { "hulltypeworker", "script.hardpoints: pad1 is a table" }, { "hulltextworker", "script.hardpoints is a table" },
		{ "hullholdsworker", "pad1: holds is \"build\", \"extension\"" }, { "hulllistworker", "pad1: takes is a list of units' names" },
		{ "hullnameworker", "healthBar, repairs and orphans, and no armoured" }, { "hullvalueworker", "script.hardpoints: pad1: targetable is true or false" },
		{ "hullcommandsworker", "pad1: commands is \"game\" with holds = \"extension\"" }, { "hullfightsworker", "pad1: fights = false does not go with holds = \"extension\"" },
		{ "hullseatworker", "pad1: targetable = true does not go with holds = \"passenger\"" },
		{ "motherrangeworker", "range is a number of map pixels, 1 to 65535" }, { "motherorphanworker", "orphans is \"die\" or \"stay\"" },
		{ "mothernameworker", "and no speed" }, { "motheremptyworker", "holds = \"drone\" needs takes" }, { "motherpadworker", "takes does not go with holds = \"aircraft\"" },
		{ "motherdocksworker", "take the same drone TANK, and must say the same range and orphans" },
		{ "fieldworker", "script.health has the name of a unit's field" }, { "methodworker", "target has the name of a weapon's field" },
		{ "answerworker", "script.FireFrom is a function, a piece, or a list of pieces" } };
	int i;
	for (i = 0; i < (int)(sizeof files / sizeof *files); i++)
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
	Worker();
	Timed();
	Faulty();
	Hostile();
	Stall();
	Nest();
	Doomed();
	Saved();
	Reader();
	Caller();
	Talker();
	Includer();
	Gunner();
	Yard();
	Hull();
	HullSet();
	Mover();
	Hoarder();
	Forms();
	Drones();
	Broken();
	DocExample();
	while (UgHostNews(line, sizeof line)) news++;
	Check(news > 0 && news <= 8, "the player is told of errors, a few at a time (%d)", news);
	UgHostTime(&t);
	printf("     %d kinds, %d units, %d threads, %u KB, %.4f ms a tick\n", t.kinds, t.units, t.threads, (unsigned)(t.memory >> 10), t.msPerTick);
	Check(t.kinds == 27 && t.units == 37, "the count of kinds and units (%d, %d)", t.kinds, t.units);
	Check(_controlfp(0, 0) == cw, "the processor's rounding is as the game left it");
	UgHostStop();
	UgHostTime(&t);
	Check(!UgHostStarted() && !t.memory && !t.units && !t.threads, "the host stops and gives everything back");
	Check(UgHostStart(&GAME) && Kind("tank", 5) > 0, "and starts again");
	UgHostStop();
	printf("%d checks, %d failed\n", s_checks, s_failed);
	return s_failed ? 1 : 0;
}
