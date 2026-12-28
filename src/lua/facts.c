/* facts.h: the tables a script is given of players, units and unit types. */
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include "lua.h"
#include "lauxlib.h"
#include "facts.h"

static const LcFacts *s_facts;                  /* of the call in progress */

static void Number(lua_State *L, const char *name, double v) { lua_pushnumber(L, v); lua_setfield(L, -2, name); }
static void Text(lua_State *L, const char *name, const char *v) { if (*v) { lua_pushstring(L, v); lua_setfield(L, -2, name); } }
/* A unit's unique name, always in capitals: the game's files do not agree on that, and Lua tells them apart. */
static void Upper(char *to, size_t size, const char *from)
{
	size_t i;
	for (i = 0; i + 1 < size && from[i]; i++) to[i] = (from[i] >= 'a' && from[i] <= 'z') ? from[i] - 32 : from[i];
	to[i] = 0;
}
static void Name(lua_State *L, const char *name, const char *v)
{
	char upper[32];
	Upper(upper, sizeof upper, v);
	Text(L, name, upper);
}
static void Bool(lua_State *L, const char *name, int v) { lua_pushboolean(L, v); lua_setfield(L, -2, name); }

static void PushResource(lua_State *L, const LcResource *r, int rates)
{
	lua_createtable(L, 0, 4);
	Number(L, "stored", r->stored);
	Number(L, "storage", r->storage);
	if (rates)
	{
		Number(L, "income", r->income);
		Number(L, "use", r->use);
	}
}

/* A player's fields: each is there under the rule the table has it by. */
enum { P_ID, P_NAME, P_RELATION, P_COLOR, P_SIDE, P_PREFIX, P_AI, P_ALIVE, P_KILLS, P_LOSSES, P_METAL, P_ENERGY, P_COUNT };
static const char *const PLAYER_FIELDS[P_COUNT] = { "id", "name", "relation", "color", "side", "prefix", "ai", "alive", "kills", "losses", "metal", "energy" };

static int PushText(lua_State *L, const char *v) { if (!*v) return 0; lua_pushstring(L, v); return 1; }
static int PushName(lua_State *L, const char *v)
{
	char upper[32];
	Upper(upper, sizeof upper, v);
	return PushText(L, upper);
}

static int PushPlayerField(lua_State *L, const LcPlayer *p, int f)
{
	static const char *const relations[] = { "", "me", "ally", "enemy" };
	switch (f)
	{
	case P_ID: lua_pushnumber(L, p->id); return 1;
	case P_NAME: lua_pushstring(L, p->name); return 1;
	case P_RELATION: return PushText(L, relations[p->relation & 3]);
	case P_COLOR: lua_pushnumber(L, p->color); return 1;
	case P_SIDE: return PushText(L, p->side);
	case P_PREFIX: return PushName(L, p->prefix);
	case P_AI: lua_pushboolean(L, p->ai); return 1;
	case P_ALIVE: lua_pushboolean(L, p->alive); return 1;
	case P_KILLS: lua_pushnumber(L, p->kills); return 1;
	case P_LOSSES: lua_pushnumber(L, p->losses); return 1;
	case P_METAL: case P_ENERGY:
		if (!p->seesEconomy) return 0;
		PushResource(L, f == P_METAL ? &p->metal : &p->energy, p->knowsRates);
		return 1;
	default: return 0;
	}
}

void LC LcPushPlayer(lua_State *L, const LcPlayer *p)
{
	int f;
	lua_createtable(L, 0, P_COUNT);
	for (f = 0; f < P_COUNT; f++)
		if (PushPlayerField(L, p, f)) lua_setfield(L, -2, PLAYER_FIELDS[f]);
}

int LC LcPlayerField(lua_State *L, const LcPlayer *p, const char *field)
{
	int f;
	for (f = 0; f < P_COUNT; f++)
		if (!strcmp(PLAYER_FIELDS[f], field)) return PushPlayerField(L, p, f);
	return 0;
}

/* A unit's fields: each is there under the rule the table has it by. */
enum { F_ID, F_NAME, F_TITLE, F_MINE, F_HEALTH, F_MAXHEALTH, F_PROGRESS, F_KILLS, F_METALMAKE, F_METALUSE, F_ENERGYMAKE, F_ENERGYUSE,
       F_BUILDING, F_BUILDPROGRESS, F_COUNT };
static const char *const UNIT_FIELDS[F_COUNT] = { "id", "name", "title", "mine", "health", "maxHealth", "progress", "kills",
	"metalMake", "metalUse", "energyMake", "energyUse", "building", "buildProgress" };

static int PushUnitField(lua_State *L, const LcUnit *u, int f)
{
	switch (f)
	{
	case F_ID: lua_pushnumber(L, u->id); return 1;
	case F_NAME: return PushName(L, u->name);
	case F_TITLE: return PushText(L, u->title);
	case F_MINE: lua_pushboolean(L, u->mine); return 1;
	case F_HEALTH: if (!u->seesHealth) return 0; lua_pushnumber(L, u->health); return 1;
	case F_MAXHEALTH: if (!u->seesHealth) return 0; lua_pushnumber(L, u->maxHealth); return 1;
	case F_PROGRESS: lua_pushnumber(L, u->progress); return 1;
	case F_KILLS: if (!u->seesEconomy) return 0; lua_pushnumber(L, u->kills); return 1;
	case F_METALMAKE: if (!u->seesEconomy) return 0; lua_pushnumber(L, u->metalMake); return 1;
	case F_METALUSE: if (!u->seesEconomy) return 0; lua_pushnumber(L, u->metalUse); return 1;
	case F_ENERGYMAKE: if (!u->seesEconomy) return 0; lua_pushnumber(L, u->energyMake); return 1;
	case F_ENERGYUSE: if (!u->seesEconomy) return 0; lua_pushnumber(L, u->energyUse); return 1;
	case F_BUILDING: return u->seesEconomy && PushName(L, u->building);
	case F_BUILDPROGRESS: if (!u->seesEconomy || !*u->building) return 0; lua_pushnumber(L, u->buildProgress); return 1;
	default: return 0;
	}
}

int LC LcUnitField(lua_State *L, const LcUnit *u, const char *field)
{
	int f;
	for (f = 0; f < F_COUNT; f++)
		if (!strcmp(UNIT_FIELDS[f], field)) return PushUnitField(L, u, f);
	return 0;
}

/* ---- Game.UnitInfo: what the mod's files say of a unit, and what a filter can ask for */

enum { K_NAME, K_TEXT, K_INT, K_DOUBLE, K_BOOL, K_MAKES };
static const struct InfoField { const char *name; int kind; size_t at; } INFO_FIELDS[] = {
#define FIELD(name, kind) { #name, kind, offsetof(LcUnitInfo, name) }
	FIELD(name, K_NAME), FIELD(title, K_TEXT), FIELD(description, K_TEXT), FIELD(side, K_TEXT),
	FIELD(metal, K_DOUBLE), FIELD(energy, K_DOUBLE), FIELD(buildTime, K_DOUBLE), FIELD(health, K_INT),
	FIELD(mobile, K_BOOL), FIELD(builds, K_BOOL), FIELD(makes, K_MAKES), FIELD(armed, K_BOOL), FIELD(makesMetal, K_BOOL),
	FIELD(metalMake, K_DOUBLE), FIELD(energyMake, K_DOUBLE), FIELD(extractsMetal, K_DOUBLE),
	FIELD(windPower, K_DOUBLE), FIELD(tidalPower, K_DOUBLE), FIELD(metalStorage, K_DOUBLE), FIELD(energyStorage, K_DOUBLE),
	FIELD(radar, K_INT), FIELD(sonar, K_INT), FIELD(jammer, K_INT), FIELD(sight, K_INT), FIELD(range, K_INT),
	FIELD(flies, K_BOOL), FIELD(hovers, K_BOOL), FIELD(water, K_BOOL), FIELD(cloaks, K_BOOL),
	FIELD(speed, K_DOUBLE), FIELD(footX, K_INT), FIELD(footY, K_INT) };
#undef FIELD
enum { INFO_FIELD_COUNT = sizeof INFO_FIELDS / sizeof INFO_FIELDS[0] };

static const struct InfoField *FieldNamed(const char *name)
{
	int i;
	for (i = 0; i < INFO_FIELD_COUNT; i++)
		if (!strcmp(INFO_FIELDS[i].name, name)) return &INFO_FIELDS[i];
	return NULL;
}

static const char *TextOf(const struct InfoField *f, const LcUnitInfo *t) { return (const char *)t + f->at; }
static double NumberOf(const struct InfoField *f, LcUnitInfo *t)
{
	if (f->kind == K_MAKES && t->makes < 0) t->makes = s_facts && s_facts->builds ? s_facts->builds(t->name, NULL) : 0;
	return f->kind == K_DOUBLE ? *(const double *)((const char *)t + f->at) : *(const int *)((const char *)t + f->at);
}

static void PushInfo(lua_State *L, LcUnitInfo *t)
{
	int i;
	lua_createtable(L, 0, INFO_FIELD_COUNT);
	for (i = 0; i < INFO_FIELD_COUNT; i++)
	{
		const struct InfoField *f = &INFO_FIELDS[i];
		if (f->kind == K_NAME) Name(L, f->name, TextOf(f, t));
		else if (f->kind == K_TEXT) Text(L, f->name, TextOf(f, t));
		else if (f->kind == K_MAKES && !(s_facts && s_facts->builds)) continue;    /* the menus are not known here */
		else if (f->kind == K_BOOL) Bool(L, f->name, NumberOf(f, t) != 0);
		else Number(L, f->name, NumberOf(f, t));
	}
}

static int IsList(lua_State *L, int i) { return lua_istable(L, i) && lua_objlen(L, i) > 0; }

/* One value a criterion names: a text, or a number to equal. */
static int Equals(lua_State *L, const char *name, const struct InfoField *f, LcUnitInfo *t)
{
	const int builtBy = !f && !strcmp(name, "builtBy");
	if (f && f->kind != K_NAME && f->kind != K_TEXT)
	{
		if (lua_type(L, -1) != LUA_TNUMBER) return luaL_error(L, "filter: %s is a number, { min = , max = } or a list of numbers", name);
		return t && NumberOf(f, t) == lua_tonumber(L, -1);
	}
	if (lua_type(L, -1) != LUA_TSTRING) return luaL_error(L, "filter: %s is a text or a list of texts", name);
	if (!t) return 0;
	if (f) return !_stricmp(TextOf(f, t), lua_tostring(L, -1));
	return builtBy ? s_facts->builds(lua_tostring(L, -1), t->name) : s_facts->builds(t->name, lua_tostring(L, -1));
}

static int Within(lua_State *L, const char *name, const struct InfoField *f, LcUnitInfo *t)
{
	const int range = lua_gettop(L);
	int fits = 1, bounds = 0;
	lua_pushnil(L);
	while (lua_next(L, range))
	{
		const char *bound = lua_type(L, -2) == LUA_TSTRING ? lua_tostring(L, -2) : "";
		const int least = !strcmp(bound, "min");
		if ((!least && strcmp(bound, "max")) || lua_type(L, -1) != LUA_TNUMBER) { bounds = 0; break; }
		if (t && !(least ? NumberOf(f, t) >= lua_tonumber(L, -1) : NumberOf(f, t) <= lua_tonumber(L, -1))) fits = 0;
		bounds++;
		lua_pop(L, 1);
	}
	if (!bounds) return luaL_error(L, "filter: %s is a number, { min = , max = } or a list of numbers", name);
	lua_settop(L, range);
	return fits;
}

/* Whether the unit fits the filter at stack place i: every criterion of it. t NULL only looks for
   mistakes in it, all of it, so that they show whatever units there are. What is slow comes after
   what is not, and the script's own test last. */
static int Fits(lua_State *L, int i, LcUnitInfo *t, int depth)
{
	int step, fits = 1;
	if (depth > 8) return luaL_error(L, "filter: more than 8 filters inside each other");
	luaL_checkstack(L, 10, "filter");
	for (step = 0; step < 3 && fits; step++)
	{
		lua_pushnil(L);
		while (fits && lua_next(L, i))
		{
			const int value = lua_gettop(L);
			const char *name = lua_type(L, -2) == LUA_TSTRING ? lua_tostring(L, -2) : NULL;
			const struct InfoField *f = name ? FieldNamed(name) : NULL;
			const int any = name && !strcmp(name, "any"), none = name && !strcmp(name, "none"), test = name && !strcmp(name, "test");
			const int menus = name && (!strcmp(name, "builtBy") || !strcmp(name, "canBuild"));
			int one = 0, n;
			if (!name) return luaL_error(L, "a filter is a table such as { flies = true }");
			if (!f && !any && !none && !test && !menus) return luaL_error(L, "filter: a unit's info has no \"%s\"", name);
			if ((menus || (f && f->kind == K_MAKES)) && !(s_facts && s_facts->builds)) return luaL_error(L, "filter: %s is not known here", name);
			if (step != (test ? 2 : any || none || menus || f->kind == K_MAKES)) { lua_settop(L, value - 1); continue; }
			if (test)
			{
				if (!lua_isfunction(L, value)) return luaL_error(L, "filter: test is a function");
				one = 1;
				if (t)
				{
					lua_pushvalue(L, value);
					PushInfo(L, t);
					lua_call(L, 1, 1);
					one = lua_toboolean(L, -1);
				}
			}
			else if (any || none)
			{
				if (!lua_istable(L, value) || (!lua_objlen(L, value) && (lua_pushnil(L), lua_next(L, value))))
					return luaL_error(L, "filter: %s is a list of filters, such as { { flies = true }, { hovers = true } }", name);
				for (n = 1; n <= (int)lua_objlen(L, value) && (!one || !t); n++)
				{
					lua_rawgeti(L, value, n);
					if (!lua_istable(L, -1)) return luaL_error(L, "filter: %s is a list of filters, such as { { flies = true }, { hovers = true } }", name);
					one = Fits(L, lua_gettop(L), t, depth + 1);
					lua_settop(L, value);
				}
				if (none) one = !one;
			}
			else if (f && f->kind == K_BOOL)
			{
				if (!lua_isboolean(L, value)) return luaL_error(L, "filter: %s is true or false", name);
				one = t && (NumberOf(f, t) != 0) == lua_toboolean(L, value);
			}
			else if (IsList(L, value))
				for (n = 1; n <= (int)lua_objlen(L, value) && (!one || !t); n++)
				{
					lua_rawgeti(L, value, n);
					one = Equals(L, name, f, t);
					lua_settop(L, value);
				}
			else if (lua_istable(L, value) && f && f->kind != K_NAME && f->kind != K_TEXT) one = Within(L, name, f, t);
			else one = Equals(L, name, f, t);
			if (t) fits = one;
			lua_settop(L, value - 1);
		}
		if (!fits) lua_settop(L, lua_gettop(L) - 1);    /* the key lua_next would have taken */
	}
	return fits;
}

typedef struct FoundInfo { LcUnitInfo info; int order; } FoundInfo;
static const struct InfoField *s_sortBy;
static int s_sortDown;
static int BySort(const void *a, const void *b)
{
	FoundInfo *x = (FoundInfo *)a, *y = (FoundInfo *)b;
	int way;
	if (s_sortBy->kind == K_NAME || s_sortBy->kind == K_TEXT) way = _stricmp(TextOf(s_sortBy, &x->info), TextOf(s_sortBy, &y->info));
	else
	{
		const double p = NumberOf(s_sortBy, &x->info), q = NumberOf(s_sortBy, &y->info);
		way = p < q ? -1 : p > q;
	}
	return way ? (s_sortDown ? -way : way) : x->order - y->order;
}

int LC LcInfoFits(lua_State *L, const LcFacts *g, int i, LcUnitInfo *t)
{
	s_facts = g;
	return Fits(L, i, t, 0);
}

/* Game.UnitInfo(filter [, "range" or "-range"]) */
static int AllInfo(lua_State *L)
{
	const int count = s_facts->infoCount();
	const char *sort = luaL_optstring(L, 2, NULL);
	const int down = sort && *sort == '-';
	const struct InfoField *by = sort ? FieldNamed(sort + down) : NULL;
	FoundInfo *found;
	int i, n = 0;
	if (sort && !by) return luaL_error(L, "sort: a unit's info has no \"%s\"", sort + down);
	Fits(L, 1, NULL, 0);
	found = (FoundInfo *)lua_newuserdata(L, (count + 1) * sizeof *found);   /* Lua's, for an error may end this anywhere */
	for (i = 0; i < count; i++)
	{
		memset(&found[n], 0, sizeof found[n]);
		found[n].order = i;
		if (s_facts->infoAt(i, &found[n].info) && Fits(L, 1, &found[n].info, 0)) n++;
	}
	s_sortBy = by;
	s_sortDown = down;
	if (by) qsort(found, n, sizeof *found, BySort);
	lua_createtable(L, n, 0);
	for (i = 0; i < n; i++) { PushInfo(L, &found[i].info); lua_rawseti(L, -2, i + 1); }
	return 1;
}

/* Game.UnitInfo(name [, filter]): that unit's, or nothing. With a filter first, a list of all that fit. */
int LC LcUnitInfoCall(lua_State *L, const LcFacts *g)
{
	LcUnitInfo t;
	const int filtered = !lua_isnoneornil(L, 2);
	s_facts = g;
	if (lua_istable(L, 1)) return AllInfo(L);
	if (!lua_isstring(L, 1)) return luaL_argerror(L, 1, "a unit's name or a filter is needed");
	if (filtered)
	{
		luaL_checktype(L, 2, LUA_TTABLE);
		Fits(L, 2, NULL, 0);
	}
	memset(&t, 0, sizeof t);
	if (!s_facts->unitInfo(lua_tostring(L, 1), &t) || (filtered && !Fits(L, 2, &t, 0))) return 0;
	PushInfo(L, &t);
	return 1;
}

void LC LcPushUnitInfo(lua_State *L, const LcFacts *g, LcUnitInfo *t)
{
	s_facts = g;
	PushInfo(L, t);
}

void LC LcPushWeaponInfo(lua_State *L, const LcWeaponInfo *w)
{
	lua_createtable(L, 0, 20);
	Text(L, "name", w->name);
	Text(L, "title", w->title);
	Number(L, "range", w->range);
	Number(L, "damage", w->damage);
	Number(L, "areaOfEffect", w->areaOfEffect);
	Number(L, "reload", w->reload);
	Number(L, "velocity", w->velocity);
	Number(L, "energy", w->energy);
	Number(L, "metal", w->metal);
#define FLAG(field) Bool(L, #field, w->field)
	FLAG(turret); FLAG(ballistic); FLAG(lineOfSight); FLAG(vlaunch); FLAG(beam); FLAG(tracks); FLAG(dropped);
	FLAG(stockpile); FLAG(commandFire); FLAG(paralyzer); FLAG(toAir); FLAG(underwater);
#undef FLAG
}
