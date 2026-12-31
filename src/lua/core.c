/* In the DLL only with LUA_ENABLE (config.h); a host's test builds it alone, with LC_STANDALONE. */
#ifndef LC_STANDALONE
#include "../DDraw/config.h"
#endif
#if defined(LC_STANDALONE) || LUA_ENABLE
#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdlib.h>
#include <xmmintrin.h>
#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"
#include "luajit.h"
#include "core.h"

void LC LcFpuEnter(LcFpu *f)
{
	unsigned short cw, lua = 0x027F;
#ifdef _MSC_VER
	__asm fnstcw cw
	__asm fldcw lua
#else
	__asm__ volatile("fnstcw %0" : "=m"(cw));
	__asm__ volatile("fldcw %0" : : "m"(lua));
#endif
	f->cw = cw;
	f->mxcsr = _mm_getcsr();
	_mm_setcsr(0x1F80);
}

void LC LcFpuLeave(const LcFpu *f)
{
	const unsigned short cw = f->cw;
#ifdef _MSC_VER
	__asm fnclex
	__asm fldcw cw
#else
	__asm__ volatile("fnclex; fldcw %0" : : "m"(cw));
#endif
	_mm_setcsr(f->mxcsr);
}

/* ---------------------------------------------------------------------------------- guards */

static void *Allocate(void *ud, void *ptr, size_t osize, size_t nsize)
{
	LcGuard *g = (LcGuard *)ud;
	void *p;
	if (!ptr) osize = 0;
	if (!nsize)
	{
		g->memory -= osize;
		free(ptr);
		return NULL;
	}
	if (g->calls && nsize > osize && (nsize > LC_MAX_BLOCK || g->memory - osize + nsize > g->memoryLimit))
	{
		g->refused = 1;
		return NULL;
	}
	p = realloc(ptr, nsize);
	if (p) g->memory += nsize - osize;
	return p;
}

lua_State *LC LcNewState(LcGuard *g, size_t memoryLimit, const char *tooLong)
{
	memset(g, 0, sizeof *g);
	g->memoryLimit = memoryLimit;
	g->tooLong = tooLong;
	return lua_newstate(Allocate, g);
}

LcGuard *LC LcGuardOf(lua_State *L)
{
	void *g;
	lua_getallocf(L, &g);
	return (LcGuard *)g;
}

void LC LcEnter(LcGuard *g, const void *stack)
{
	if (!g->calls++)
	{
		g->stack = (const char *)stack;
		g->lines = 0;
		g->over = 0;
		g->slow = 0;
		g->inner = 0;
		g->innerArmed = 0;
		g->innerLines = 0;
		g->began = GetTickCount();
	}
}

void LC LcLeave(LcGuard *g)
{
	if (!--g->calls && !g->slow && GetTickCount() - g->began > LC_SLOW_MS) g->slow = 1;   /* a call of few instructions */
}

/* Runs every LC_SLICE instructions, in which the processor's stack cannot grow by much. */
static void Hook(lua_State *L, lua_Debug *ar)
{
	LcGuard *const g = LcGuardOf(L);
	char here;
	(void)ar;
	if (!g->over)
	{
		if ((size_t)((uintptr_t)g->stack - (uintptr_t)&here) > LC_MAX_C_STACK) g->over = LC_OVER_DEPTH;
		else if (g->counted && --g->slices <= 0)
		{
			g->slices = 0;                      /* spent, and no lower: what is left is shared (LcHold) */
			g->over = LC_OVER_COUNT;
		}
		else
		{   /* the clock only marks the call, unless the host has it end one: it is not the same on every machine (core.h) */
			if (!g->slow && GetTickCount() - g->began > LC_SLOW_MS) g->slow = 1;
			if (!g->slow || !g->clockEnds) return;
			g->over = LC_OVER_CLOCK;
		}
		lua_sethook(L, Hook, LUA_MASKCOUNT, 1);
	}
	luaL_error(L, "%s", g->over == LC_OVER_DEPTH ? "functions call one another too deep through string.gsub, table.sort, a coroutine or the like"
	                                             : g->tooLong);
}

void LC LcArm(lua_State *L, int instructions)
{
	LcGuard *const g = LcGuardOf(L);
	g->over = 0;
	g->counted = instructions > 0;
	if (g->calls <= 1) g->slices = instructions / LC_SLICE;
	else if (!g->innerArmed)
	{   /* the first call made inside the outermost: the count they share starts */
		g->innerArmed = 1;
		g->slices = instructions / LC_SLICE;
	}
	else if (g->counted && g->slices <= 0) g->over = LC_OVER_COUNT;    /* inside another: the shared count is spent */
	lua_sethook(L, Hook, LUA_MASKCOUNT, g->over ? 1 : LC_SLICE);
}

/* LuaJIT's countdown to the next call of the hook, and its debt (3rdparty/luajit/src/lj_dispatch.c). */
LUA_API int lua_tadr_getcount(lua_State *L, int *debt);
LUA_API void lua_tadr_setcount(lua_State *L, int count, int debt);

void LC LcHold(lua_State *L, LcHeld *held)
{
	LcGuard *const g = LcGuardOf(L);
	held->over = g->over;
	held->counted = g->counted;
	held->slices = g->slices;
	held->count = lua_tadr_getcount(L, &held->debt);
	held->lines = g->lines;
	if (g->calls == 1)
	{   /* from the outermost: the call inside counts from the shared count, and writes from the shared lines */
		g->slices = g->inner;
		g->lines = g->innerLines;
	}
}

void LC LcResume(lua_State *L, const LcHeld *held)
{
	LcGuard *const g = LcGuardOf(L);
	if (g->calls == 1)
	{   /* the outermost again, with its own count and lines */
		g->inner = g->slices;
		g->slices = held->slices;
		g->innerLines = g->lines;
		g->lines = held->lines;
	}                                           /* else one inside it, which goes on from the shared count and lines */
	g->over = held->over;
	g->counted = held->counted;
	lua_sethook(L, Hook, LUA_MASKCOUNT, g->over ? 1 : LC_SLICE);
	if (!g->over) lua_tadr_setcount(L, held->count, held->debt);    /* at the instruction it was at, at every depth */
}

void LC LcDisarm(lua_State *L) { lua_sethook(L, NULL, 0, 0); }

const char *LC LcLine(lua_State *L)
{
	LcGuard *const g = LcGuardOf(L);
	const int n = lua_gettop(L);
	int i;
	if (g->lines >= LC_MAX_LINES) luaL_error(L, "more than %d lines written in one call", LC_MAX_LINES);
	g->lines++;
	lua_getglobal(L, "tostring");
	for (i = 1; i <= n; i++)
	{
		lua_pushvalue(L, n + 1);
		lua_pushvalue(L, i);
		lua_call(L, 1, 1);
		if (!lua_isstring(L, -1)) luaL_error(L, "tostring must give a text");
		if (i > 1) { lua_pushliteral(L, " "); lua_insert(L, -2); }
	}
	if (!n) lua_pushliteral(L, "");
	else lua_concat(L, n > 1 ? 2 * n - 1 : n);
	return lua_tostring(L, -1);
}

/* ---------------------------------------------------------------------------------- the libraries */

static const char XPCALL[] =
	"local pcall = pcall\n"
	"local function caught(handler, ok, ...)\n"
	"	if ok then return true, ... end\n"
	"	return false, handler(...)\n"
	"end\n"
	"function xpcall(call, handler, ...) return caught(handler, pcall(call, ...)) end\n";

void LC LcPushXpcall(lua_State *L) { lua_getfield(L, LUA_REGISTRYINDEX, "xpcall"); }

void LC LcOpenLibraries(lua_State *L)
{
	static const struct { const char *name; lua_CFunction open; } libs[] = {
		{ "", luaopen_base }, { LUA_TABLIBNAME, luaopen_table }, { LUA_STRLIBNAME, luaopen_string },
		{ LUA_MATHLIBNAME, luaopen_math }, { LUA_BITLIBNAME, luaopen_bit }, { LUA_JITLIBNAME, luaopen_jit } };
	/* what could read a file, run bytecode or reach out of the state */
	static const char *const gone[] = { "dofile", "loadfile", "load", "loadstring", "require", "module", "package",
		"jit", "newproxy", "gcinfo", "collectgarbage" };
	int i;
	for (i = 0; i < (int)(sizeof libs / sizeof libs[0]); i++)
	{
		lua_pushcfunction(L, libs[i].open);
		lua_pushstring(L, libs[i].name);
		lua_call(L, 1, 0);
	}
	for (i = 0; i < (int)(sizeof gone / sizeof gone[0]); i++) { lua_pushnil(L); lua_setglobal(L, gone[i]); }
	lua_getglobal(L, "string");
	lua_pushnil(L);
	lua_setfield(L, -2, "dump");
	lua_pop(L, 1);
	luaJIT_setmode(L, 0, LUAJIT_MODE_ENGINE | LUAJIT_MODE_OFF);
	lua_getglobal(L, "xpcall");
	lua_setfield(L, LUA_REGISTRYINDEX, "xpcall");
	if (luaL_loadbuffer(L, XPCALL, sizeof XPCALL - 1, "=TA")) lua_error(L);
	lua_call(L, 0, 0);
}

int LC LcLoadText(lua_State *L, const void *data, size_t size, const char *path)
{
	char chunk[MAX_PATH + 2];
	_snprintf(chunk, sizeof chunk - 1, "@%s", path);
	chunk[sizeof chunk - 1] = 0;
	return luaL_loadbufferx(L, (const char *)data, size, chunk, "t");
}

int LC LcInsideGame(const char *name)
{
	static const char *const DEVICES[] = { "COM", "LPT", "CON", "PRN", "AUX", "NUL", "CONIN$", "CONOUT$" };
	const char *part = name;
	size_t d;
	if (!*name || *name == '\\' || *name == '/' || strchr(name, ':') || strstr(name, "..")) return 0;
	while (part)
	{
		for (d = 0; d < sizeof DEVICES / sizeof DEVICES[0]; d++)
		{
			const size_t n = strlen(DEVICES[d]);
			const char *rest = part + n;
			if (_strnicmp(part, DEVICES[d], n)) continue;
			if (d < 2)
			{   /* COM and LPT with a digit, or a superscript 1, 2 or 3 (0xB9, 0xB2, 0xB3), which Windows takes as one */
				const unsigned char c = (unsigned char)*rest;
				if ((c < '0' || c > '9') && c != 0xB9 && c != 0xB2 && c != 0xB3) continue;
				rest++;
			}
			if (!*rest || *rest == '.' || *rest == '\\' || *rest == '/' || *rest == ' ') return 0;
		}
		part += strcspn(part, "\\/");
		part = *part ? part + 1 : NULL;
	}
	return 1;
}

int LC LcTraceback(lua_State *L)
{
	const char *msg = lua_tostring(L, 1);
	if (!msg) msg = "an error that is not a text";
	luaL_traceback(L, L, msg, 1);
	return 1;
}
#endif
