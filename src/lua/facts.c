/* facts.h: the tables a script is given of players, units and unit types. In the DLL only with LUA_ENABLE
   (config.h); a host's test builds it alone, with LC_STANDALONE. */
#ifndef LC_STANDALONE
#include "../DDraw/config.h"
#endif
#if defined(LC_STANDALONE) || LUA_ENABLE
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

int LC LcPlayerField(lua_State *L, const LcPlayer *p, const char *field)
{
	int f;
	for (f = 0; f < P_COUNT; f++)
		if (!strcmp(PLAYER_FIELDS[f], field)) return PushPlayerField(L, p, f);
	return 0;
}

/* A unit's fields: each is there only where the game shows it. */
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

const int LC_STATES[LC_STATE_COUNT] = { 1, 20, 6, 5, 18, 19, 3, 2 };

void LC LcPushLayer(lua_State *L, int layer)
{
	lua_pushstring(L, layer == LC_LAYER_AIR ? "air" : layer == LC_LAYER_CARRIED ? "carried" : "ground");
}

void LC LcPushOrder(lua_State *L, const LcOrder *o)
{
	lua_createtable(L, 0, 5);
	lua_pushlstring(L, o->kind, strnlen(o->kind, sizeof o->kind));
	lua_setfield(L, -2, "kind");
	if (o->x == 0 && o->y == 0 && o->z == 0) return;
	Number(L, "x", o->x);
	Number(L, "y", o->y);
	Number(L, "z", o->z);
}

int LC LcPushState(lua_State *L, int state, int v)
{
	static const char *const MOVES[] = { "hold", "maneuver", "roam" }, *const FIRES[] = { "hold", "return", "atwill" };
	if (state != LC_STATE_FIRE && state != LC_STATE_MOVE) { lua_pushboolean(L, v != 0); return 1; }
	if (v < 0 || v > 2) return 0;
	lua_pushstring(L, state == LC_STATE_FIRE ? FIRES[v] : MOVES[v]);
	return 1;
}

void LC LcPushQueue(lua_State *L, const LcQueued *q, int count)
{
	int i;
	lua_createtable(L, count, 0);
	for (i = 0; i < count; i++)
	{
		lua_createtable(L, 0, 2);
		Name(L, "name", q[i].name);
		Number(L, "count", q[i].count);
		lua_rawseti(L, -2, i + 1);
	}
}

void LC LcPushValue(lua_State *L, const LcValue *v)
{
	if (v->is == LC_VALUE_NUMBER) lua_pushnumber(L, v->number);
	else if (v->is == LC_VALUE_TEXT) lua_pushstring(L, v->text);
	else lua_pushboolean(L, v->is == LC_VALUE_TRUE);
}

void LC LcPushUnitInfo(lua_State *L, const LcFacts *g, LcUnitInfo *t)
{
	s_facts = g;
	PushInfo(L, t);
}

/* ---- Game.Units: which units, by one filter in every host */

enum { FILTER_TEXT = 31 };
static const char *const ROLES[] = { "build", "extension", "drone", "aircraft", "passenger" };

void LC LcFilterText(lua_State *L, const char *key, char to[32])
{
	size_t n = 0;
	const char *text = lua_type(L, -1) == LUA_TSTRING ? lua_tolstring(L, -1, &n) : NULL;
	if (!text || !n || n > FILTER_TEXT || memchr(text, 0, n)) luaL_error(L, "a filter's %s is a text of 1 to 31 bytes", key);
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
		if (!strcmp(who, "me")) owners |= LC_OWNER_ME;
		else if (!strcmp(who, "ally")) owners |= LC_OWNER_ALLY;
		else if (!strcmp(who, "enemy")) owners |= LC_OWNER_ENEMY;
		else luaL_error(L, WHO);
		lua_pop(L, 1);
	}
	if (!owners) luaL_error(L, WHO);
	return owners;
}

int LC LcFilterField(lua_State *L, const LcUnitsHost *h, const char *key, LcFilter *f)
{
	if (!strcmp(key, "category")) LcFilterText(L, key, f->category);
	else if (!strcmp(key, "owner")) f->owners = OwnersGiven(L);
	else if (!strcmp(key, "near"))
	{
		f->near_ = h->unitGiven(L, -1);
		if (!f->near_) luaL_error(L, "a filter's near is a unit, such as near = %s, and within how far from it", h->example);
	}
	else if (!strcmp(key, "within"))
	{
		const double v = lua_type(L, -1) == LUA_TNUMBER ? lua_tonumber(L, -1) : -1;
		if (!(v >= 0 && v <= 65535)) luaL_error(L, "a filter's within is a distance from 0 to 65535 map pixels");
		f->within = (int)v;
	}
	else if (!strcmp(key, "builder"))
	{
		f->builtBy = h->unitGiven(L, -1);
		if (!f->builtBy) luaL_error(L, "a filter's builder is a unit, such as builder = %s", h->example);
	}
	else return 0;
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
	for (i = 0; i < (int)(sizeof ROLES / sizeof ROLES[0]); i++) if (!strcmp(ROLES[i], text)) return 1;
	return 0;
}
static int IsCategory(const char *text) { return *text && strlen(text) <= FILTER_TEXT; }

/* Whether the unit's type fits the filter at stack place `filter`, each type asked once: what was
   found is in the table at `known`. */
static int TypeFits(lua_State *L, const LcUnitsHost *h, int id, int filter, int known)
{
	char name[32] = "";
	int fits;
	h->typeName(id, name);
	if (!name[0]) return 0;                     /* a unit that hides what it is */
	lua_getfield(L, known, name);
	if (lua_isnil(L, -1))
	{
		LcUnitInfo t;
		memset(&t, 0, sizeof t);
		fits = h->facts->unitInfo(name, &t) && LcInfoFits(L, h->facts, filter, &t);
		lua_pushboolean(L, fits);
		lua_setfield(L, known, name);
	}
	else fits = lua_toboolean(L, -1);
	lua_pop(L, 1);
	return fits;
}

int LC LcUnitsCall(lua_State *L, const LcUnitsHost *h)
{
	enum { FILTER = 1, INFO = 2, KNOWN = 3, ROLE = 4, CATEGORY = 5 };
	LcFilter f;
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
			if (!strcmp(key, "selected"))
			{
				if (!h->selects) return luaL_error(L, "filter: what the player has selected is known to widgets alone");
				if (!lua_isboolean(L, -1)) return luaL_error(L, "filter: selected is true or false");
				f.selected = lua_toboolean(L, -1) ? LC_SELECTED : LC_NOT_SELECTED;
			}
			else if (!strcmp(key, "host"))
			{
				host = h->unitGiven(L, -1);
				if (!host) return luaL_error(L, "a filter's host is a unit, such as host = %s", h->example);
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
			else if (!strcmp(key, "name") && !lua_istable(L, -1)) LcFilterText(L, key, f.name);
			else if (!LcFilterField(L, h, key, &f))
			{   /* the types' own fields: a filter of Game.UnitInfo's */
				lua_pushvalue(L, -2);
				lua_pushvalue(L, -2);
				lua_rawset(L, INFO);
				info = 1;
			}
			lua_pop(L, 1);
		}
	}
	if (f.within >= 0 && !f.near_) return luaL_error(L, "a filter's within goes with near: near = %s", h->example);
	if (info)
	{
		if (!h->facts->unitInfo) return luaL_error(L, "filter: the mod's units are not known here");
		LcInfoFits(L, h->facts, INFO, NULL);
	}
	count = h->units(&f, ids, room);
	if (count > room)
	{   /* more than most players have: again, with room for all */
		room = count;
		ids = (int *)lua_newuserdata(L, (size_t)room * sizeof *ids);
		count = h->units(&f, ids, room);
	}
	if (count > room) count = room;
	for (i = 0; i < count; i++)
	{
		if (host && h->hostOf(ids[i]) != host) continue;
		if (!lua_isnil(L, ROLE))
		{
			const char *role = h->roleOf(ids[i]);
			if (!role || !AmongTexts(L, ROLE, role)) continue;
		}
		if (!lua_isnil(L, CATEGORY))
		{
			LcFilter one;
			int k, is = 0;
			memset(&one, 0, sizeof one);
			one.within = -1;
			one.owners = LC_OWNER_ME | LC_OWNER_ALLY | LC_OWNER_ENEMY;
			for (k = 1; k <= (int)lua_objlen(L, CATEGORY) && !is; k++)
			{
				const char *text;
				lua_rawgeti(L, CATEGORY, k);
				text = lua_tostring(L, -1);     /* a text, by TextsGiven; the filter's own test may have changed it since */
				memset(one.category, 0, sizeof one.category);
				if (text && strlen(text) <= FILTER_TEXT) memcpy(one.category, text, strlen(text));
				lua_pop(L, 1);
				is = one.category[0] && h->passes(ids[i], &one);
			}
			if (!is) continue;
		}
		if (info && !TypeFits(L, h, ids[i], INFO, KNOWN)) continue;
		ids[n++] = ids[i];
	}
	h->push(L, ids, n);
	return 1;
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
#endif
