/* In the DLL only with LUA_WIDGETS_ENABLE; host_test.py builds it alone, with WG_STANDALONE. */
#ifndef WG_STANDALONE
#include "../DDraw/config.h"
#endif
#if defined(WG_STANDALONE) || LUA_WIDGETS_ENABLE
#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <process.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <xmmintrin.h>
#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"
#include "luajit.h"
#include "host.h"

#define MAX_WIDGETS 64
#define MAX_COMMANDS 4096
#define MAX_IMAGES 512
#define MEMORY_LIMIT (64u << 20)                /* a widget's Lua memory, and its pictures' */
#define TIME_LIMIT_MS 1000                      /* one call into Lua */

enum { IMAGE_MINIMAP = -1, IMAGE_MEGAMAP = -2, IMAGE_BUTTON = -1000 };  /* a button's: IMAGE_BUTTON - id */

enum { C_BOX, C_FRAME, C_LINE, C_CIRCLE, C_TEXT, C_IMAGE, C_PANEL, C_MINIMAP, C_MEGAMAP, C_BUTTON, C_CAMERA, C_AREA };
enum { AREA_MENU = 100 };                       /* a button of the build menu: the host's own, a cover to the game */
typedef struct Command
{
	unsigned char kind, area, bold, align, shadow;
	short size;
	int x, y, w, h, n;                          /* n: thickness, picture, alpha, button */
	int m;
	WgColor color;
	short border[4];                            /* a panel's, in its picture; tiled, and its scale */
	int tile;
	double scale;
	int frame, part[4];                         /* of the picture; part[2] 0: all of it */
	int how;                                    /* it is resized */
	int text, face;                             /* offsets into the widget's strings, -1 = none */
} Command;

/* A .GAF file that images are from: the game's own copy, or ours when the game has none. */
typedef struct GafFile { char path[MAX_PATH]; WgGaf gaf; void *own; int users; struct GafFile *next; } GafFile;

typedef struct Widget
{
	char file[MAX_PATH], name[64], description[128], author[64], why[512];
	lua_State *L;
	int self;                                   /* the widget's table, in the registry */
	int state, on, parts, layer;
	int has;                                    /* bit per function below */
	double refresh, drawnAt;                    /* refresh < 0: only when asked */
	int keepsOrders;                            /* asked for in the last Draw */
	int redraw, ready, filesLoaded, sizeW, sizeH;
	double sizeScale;
	size_t memory, imageMemory;
	Command *commands;
	int commandCount, commandRoom;
	char *strings;
	int stringSize, stringRoom;
	WgImage *images[MAX_IMAGES];
	char *imageNames[MAX_IMAGES];
	struct GafFile *gafs[MAX_IMAGES];           /* the file of each, if it is a sprite */
	int imageCount;
	char noPicture[1024];                       /* "|NAME|..." of the types TA.UnitImage found nothing for, */
	double noPictureAt;                         /* since then: another unit selected may have them */
	WgScaled *scaledMap, *scaledMega, *scaledButtons[64];
	int megaW, megaH;                           /* the room TA.MegamapImage was last asked for, in screen pixels */
	struct { char name[32], face[64]; int rows; } fonts[8];     /* rows: the height of one of TA's own */
	int fontCount;
	double ms;
} Widget;

enum { F_START, F_STOP, F_RESIZE, F_UPDATE, F_DRAW, F_DOWN, F_UP, F_MOVE, F_WHEEL, F_KEYDOWN, F_KEYUP, F_COUNT };
static const char *const FUNCTIONS[F_COUNT] = { "Start", "Stop", "Resize", "Update", "Draw", "MouseDown", "MouseUp",
	"MouseMove", "MouseWheel", "KeyDown", "KeyUp" };

static const WgGame *G;
static Widget *s_widgets[MAX_WIDGETS];          /* by layer: the first is drawn first */
static int s_count, s_parts, s_screenW, s_screenH;
static double s_now, s_frameRate;
static double s_scale = 1;                      /* screen pixels to one of a widget's */
static Widget *s_capture;                       /* got the MouseDown, so gets what follows */
static int s_mayPress;                          /* one press of a game button for one real press */
static int s_menuPress, s_menuRight;            /* a press on the build menu, for after the call into Lua */
static int s_menuHeld;                          /* the mouse button that made one is still down */
static int s_drawing, s_running;                /* depth of calls into Lua */
static GafFile *s_gafs;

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

/* ---------------------------------------------------------------------------------- guards */

/* The game's simulation depends on how the processor rounds. Lua gets its own settings and the
   game gets its back, whatever Lua or a library it calls did to them. */
typedef struct Fpu { unsigned short cw; unsigned mxcsr; } Fpu;
static void FpuEnter(Fpu *f)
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
static void FpuLeave(const Fpu *f)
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

/* A call that takes too long is stopped by a hook, which only another thread can set in time.
   LuaJIT is built so that its compiled loops look at the hook too (LUAJIT_ENABLE_CHECKHOOK). */
static CRITICAL_SECTION s_watchLock;
static HANDLE s_watchWake, s_watchThread;
static lua_State *volatile s_watched;
static DWORD s_watchStart;
static volatile LONG s_watchQuit;

static void TooLong(lua_State *L, lua_Debug *ar)
{
	(void)ar;
	luaL_error(L, "ran for over a second and was stopped");
}

static unsigned __stdcall Watch(void *unused)
{
	(void)unused;
	while (!s_watchQuit)
	{
		WaitForSingleObject(s_watchWake, s_watched ? 50 : INFINITE);
		EnterCriticalSection(&s_watchLock);
		if (s_watched && GetTickCount() - s_watchStart > TIME_LIMIT_MS)
			lua_sethook(s_watched, TooLong, LUA_MASKCOUNT, 1);
		LeaveCriticalSection(&s_watchLock);
	}
	return 0;
}

static void *Allocate(void *ud, void *ptr, size_t osize, size_t nsize)
{
	Widget *w = (Widget *)ud;
	void *p;
	if (!ptr) osize = 0;
	if (!nsize)
	{
		w->memory -= osize;
		free(ptr);
		return NULL;
	}
	/* only inside a protected call: refused outside one, Lua would end the process */
	if (s_running && nsize > osize && w->memory - osize + nsize > MEMORY_LIMIT) return NULL;
	p = realloc(ptr, nsize);
	if (p) w->memory += nsize - osize;
	return p;
}

/* Only for an error outside every protected call, after which Lua ends the process. */
static int Panic(lua_State *L)
{
	Log("[Widgets] Lua gave up: %s", lua_tostring(L, -1));
	return 0;
}

static int Traceback(lua_State *L)
{
	const char *msg = lua_tostring(L, 1);
	if (!msg) msg = "an error that is not a text";
	luaL_traceback(L, L, msg, 1);
	return 1;
}

/* Calls the function under its nargs arguments. 0 and the error on the stack if it failed. */
static int Call(Widget *w, int nargs, int nresults)
{
	lua_State *L = w->L;
	const int base = lua_gettop(L) - nargs;
	const double start = Milliseconds();
	lua_State *outer;
	DWORD outerStart;
	Fpu fpu;
	int failed;

	lua_pushcfunction(L, Traceback);
	lua_insert(L, base);
	EnterCriticalSection(&s_watchLock);
	outer = s_watched;
	outerStart = s_watchStart;
	s_watched = L;
	s_watchStart = GetTickCount();
	LeaveCriticalSection(&s_watchLock);
	if (!outer) SetEvent(s_watchWake);
	FpuEnter(&fpu);
	s_running++;
	failed = lua_pcall(L, nargs, nresults, base);
	s_running--;
	FpuLeave(&fpu);
	EnterCriticalSection(&s_watchLock);
	s_watched = outer;
	s_watchStart = outerStart;
	lua_sethook(L, NULL, 0, 0);
	LeaveCriticalSection(&s_watchLock);
	lua_remove(L, base);
	w->ms += Milliseconds() - start;
	return !failed;
}

/* ---------------------------------------------------------------------------------- a widget's end */

static void LeaveGaf(GafFile *f)
{
	GafFile **at = &s_gafs;
	if (!f || --f->users) return;
	while (*at != f) at = &(*at)->next;
	*at = f->next;
	if (f->own) G->release(f->own);
	free(f);
}

static void FreeImages(Widget *w)
{
	int i;
	for (i = 0; i < w->imageCount; i++)
	{
		WgImageFree(w->images[i]);
		free(w->imageNames[i]);
		LeaveGaf(w->gafs[i]);
		w->gafs[i] = NULL;
	}
	w->imageCount = 0;
	w->imageMemory = 0;
	w->noPicture[0] = 0;
}

static void Close(Widget *w)
{
	if (w->L)
	{
		Fpu fpu;
		FpuEnter(&fpu);
		lua_close(w->L);
		FpuLeave(&fpu);
	}
	w->L = NULL;
	w->has = 0;
	w->ready = 0;
	w->filesLoaded = 0;
	w->commandCount = 0;
	w->stringSize = 0;
	FreeImages(w);
	if (s_capture == w) s_capture = NULL;
}

static void Fail(Widget *w, const char *doing, const char *why)
{
	char *cut;
	_snprintf(w->why, sizeof w->why - 1, "%s: %s", doing, why ? why : "no reason given");
	Log("[Widgets] %s stopped in %s", w->file, w->why);
	if ((cut = strchr(w->why, '\n')) != NULL) *cut = 0;     /* the log has the call stack */
	w->state = WG_FAILED;
	/* never from inside its own Lua: the callers are all outside it */
	Close(w);
}

/* The field itself, never one a metatable makes up: these calls have no protection around them. */
static void RawField(lua_State *L, int table, const char *name)
{
	lua_pushstring(L, name);
	lua_rawget(L, table);
}

/* Pushes self's function and self. 0 = the widget does not have it. */
static int Push(Widget *w, int f)
{
	if (!w->L || !(w->has & 1 << f)) return 0;
	lua_settop(w->L, 0);
	lua_rawgeti(w->L, LUA_REGISTRYINDEX, w->self);
	RawField(w->L, 1, FUNCTIONS[f]);
	lua_insert(w->L, -2);
	return 1;
}

static int Run(Widget *w, int f, int nargs, int nresults)
{
	if (Call(w, nargs + 1, nresults)) return 1;
	Fail(w, FUNCTIONS[f], lua_tostring(w->L, -1));
	return 0;
}

/* ---------------------------------------------------------------------------------- the TA library */

static Widget *Self(lua_State *L)
{
	Widget *w;
	lua_getallocf(L, (void **)&w);
	return w;
}

static int Int(lua_State *L, int i)
{
	const double v = luaL_checknumber(L, i);
	if (!(v > -1e6 && v < 1e6)) return luaL_argerror(L, i, "not a place on a screen");
	return (int)(v < 0 ? v - 0.5 : v + 0.5);
}

static int Px(double v)
{
	v *= s_scale;
	return (int)(v < 0 ? v - 0.5 : v + 0.5);
}

/* A place and size of the widget's, in screen pixels. The edges are rounded, not the size, so that
   what touches still does; and nothing gets too thin to see. */
static void Place(Command *c, int x, int y, int w, int h)
{
	c->x = Px(x);
	c->y = Px(y);
	c->w = Px((double)x + w) - c->x;
	c->h = Px((double)y + h) - c->y;
	if (w > 0 && c->w < 1) c->w = 1;
	if (h > 0 && c->h < 1) c->h = 1;
}

static void PushPlace(lua_State *L, double pixels) { lua_pushnumber(L, pixels / s_scale); }

/* 0xRRGGBB, or TA.Color's answer, which holds how see-through it is above those 24 bits */
static WgColor ToColor(lua_State *L, int i, double v)
{
	const WgColor c = v >= 0 && v < 4294967296.0 ? (WgColor)v : 0;
	if (v < 0 || v >= 4294967296.0) luaL_argerror(L, i, "not a colour");
	return c >> 24 ? c : c | 0xFF000000u;
}

static Command *Add(lua_State *L, int kind)
{
	Widget *w = Self(L);
	Command *c;
	if (s_drawing != 1) luaL_error(L, "only Draw can draw");
	if (w->commandCount == w->commandRoom)
	{
		Command *more;
		const int room = w->commandRoom ? w->commandRoom * 2 : 64;
		if (room > MAX_COMMANDS) luaL_error(L, "more than %d things drawn in one Draw", MAX_COMMANDS);
		more = (Command *)realloc(w->commands, room * sizeof *more);
		if (!more) luaL_error(L, "out of memory");
		w->commands = more;
		w->commandRoom = room;
	}
	c = &w->commands[w->commandCount];
	memset(c, 0, sizeof *c);
	c->kind = (unsigned char)kind;
	c->text = c->face = -1;
	return c;
}

static int Keep(lua_State *L, const char *text)
{
	Widget *w = Self(L);
	const int len = (int)strlen(text) + 1, at = w->stringSize;
	if (w->stringSize + len > w->stringRoom)
	{
		const int room = max(w->stringRoom * 2, w->stringSize + len + 1024);
		char *more = room > 1 << 20 ? NULL : (char *)realloc(w->strings, room);
		if (!more) luaL_error(L, "too much text drawn in one Draw");
		w->strings = more;
		w->stringRoom = room;
	}
	memcpy(w->strings + at, text, len);
	w->stringSize += len;
	return at;
}

static int T_DrawBox(lua_State *L)
{
	Command c = *Add(L, C_BOX);
	Place(&c, Int(L, 1), Int(L, 2), Int(L, 3), Int(L, 4));
	c.color = ToColor(L, 5, luaL_checknumber(L, 5));
	if (!lua_isnoneornil(L, 6)) { c.kind = C_FRAME; c.n = max(1, Px(min(Int(L, 6), 100))); }
	Self(L)->commands[Self(L)->commandCount++] = c;
	return 0;
}

static int T_DrawLine(lua_State *L)
{
	Command c = *Add(L, C_LINE);
	c.x = Px(Int(L, 1)); c.y = Px(Int(L, 2)); c.w = Px(Int(L, 3)); c.h = Px(Int(L, 4));
	c.color = ToColor(L, 5, luaL_checknumber(L, 5));
	Self(L)->commands[Self(L)->commandCount++] = c;
	return 0;
}

static int T_DrawCircle(lua_State *L)
{
	Command c = *Add(L, C_CIRCLE);
	const int r = Int(L, 3);
	c.x = Px(Int(L, 1)); c.y = Px(Int(L, 2));
	if (r < 0) return luaL_argerror(L, 3, "less than nothing");
	c.w = Px(lua_tonumber(L, 3));
	c.color = ToColor(L, 4, luaL_checknumber(L, 4));
	if (!lua_isnoneornil(L, 5)) c.n = max(1, Px(min(Int(L, 5), 100)));
	Self(L)->commands[Self(L)->commandCount++] = c;
	return 0;
}

/* The options enlarge and shrink of the table at i, for draw.h. */
static int Resizing(lua_State *L, int i)
{
	static const char *const enlarge[] = { "nearest", "smooth", "sharp", NULL };    /* WG_NEAREST, WG_SMOOTH, WG_AREA */
	static const char *const shrink[] = { "nearest", "smooth", "average", NULL };
	int n, how = 0;
	for (n = 0; n < 2; n++)
	{
		const char *const *names = n ? shrink : enlarge, *name;
		int k = 0;
		lua_getfield(L, i, n ? "shrink" : "enlarge");
		if (!lua_isnil(L, -1))
		{
			name = lua_tostring(L, -1);
			while (names[k] && (!name || strcmp(name, names[k]))) k++;
			if (!names[k]) return luaL_error(L, "%s is \"nearest\", \"smooth\" or \"%s\"", n ? "shrink" : "enlarge", names[2]);
			how |= (k + 1) << n * 4;
		}
		lua_pop(L, 1);
	}
	return how;
}

static void Style(lua_State *L, int i, WgTextStyle *s)
{
	memset(s, 0, sizeof *s);
	s->size = Px(14);
	s->color = 0xFFFFFFFFu;
	if (lua_isnoneornil(L, i)) return;
	luaL_checktype(L, i, LUA_TTABLE);
	s->how = Resizing(L, i);
	lua_getfield(L, i, "color");
	if (!lua_isnil(L, -1)) s->color = ToColor(L, i, luaL_checknumber(L, -1));
	lua_getfield(L, i, "bold");
	s->bold = lua_toboolean(L, -1);
	lua_getfield(L, i, "shadow");
	s->shadow = lua_toboolean(L, -1);
	lua_getfield(L, i, "align");
	if (!lua_isnil(L, -1))
	{
		const char *a = luaL_checkstring(L, -1);
		s->align = !strcmp(a, "center") ? 1 : !strcmp(a, "right") ? 2 : 0;
		if (!s->align && strcmp(a, "left")) luaL_error(L, "align is \"left\", \"center\" or \"right\", not \"%s\"", a);
	}
	lua_getfield(L, i, "font");
	if (!lua_isnil(L, -1))
	{   /* stays on the stack, so the text stays */
		const Widget *w = Self(L);
		int f;
		s->face = luaL_checkstring(L, -1);
		for (f = 0; f < w->fontCount; f++)
			if (!strcmp(w->fonts[f].name, s->face))
			{
				s->face = w->fonts[f].face;
				if (w->fonts[f].rows) s->size = Px(w->fonts[f].rows);
				break;
			}
	}
	lua_getfield(L, i, "size");
	if (!lua_isnil(L, -1)) s->size = Px(max(1, min(luaL_checknumber(L, -1), 200)));
}

static int T_DrawText(lua_State *L)
{
	WgTextStyle s;
	Command c;
	const char *text = luaL_checkstring(L, 1);
	Add(L, C_TEXT);
	Style(L, 4, &s);
	c = *Add(L, C_TEXT);
	c.x = Px(Int(L, 2)); c.y = Px(Int(L, 3));
	c.size = (short)s.size;
	c.bold = (unsigned char)s.bold;
	c.align = (unsigned char)s.align;
	c.shadow = (unsigned char)s.shadow;
	c.how = s.how;
	c.color = s.color;
	c.text = Keep(L, text);
	if (s.face) c.face = Keep(L, s.face);
	Self(L)->commands[Self(L)->commandCount++] = c;
	return 0;
}

static int T_TextSize(lua_State *L)
{
	WgTextStyle s;
	int w, h;
	const char *text = luaL_checkstring(L, 1);
	Style(L, 2, &s);
	WgMeasureText(text, &s, &w, &h);
	PushPlace(L, w);
	PushPlace(L, h);
	return 2;
}

static int ButtonId(lua_State *L, int i, char name[20])
{
	int id;
	const char *n;
	luaL_checktype(L, i, LUA_TTABLE);
	lua_getfield(L, i, "id");
	lua_getfield(L, i, "name");
	id = (int)lua_tointeger(L, -2);
	n = lua_tostring(L, -1);
	if (!id || !n) return luaL_argerror(L, i, "not a button from TA.PanelButtons() or TA.BuildMenu()");
	Copy(name, 20, n);
	lua_pop(L, 2);
	return id;
}

/* The frame and the part of a picture that the table at i asks for; i 0: no table. w, h: its size. */
static WgImage *Choose(lua_State *L, WgImage *image, int i, Command *c, int *w, int *h)
{
	const int table = i && !lua_isnoneornil(L, i);
	int k;
	if (table)
	{
		luaL_checktype(L, i, LUA_TTABLE);
		lua_getfield(L, i, "frame");
		c->frame = lua_isnil(L, -1) ? 0 : (int)luaL_checkinteger(L, -1) - 1;
		if (c->frame < 0 || c->frame >= WgImageFrames(image))
			luaL_error(L, "frame %d of a picture with %d", c->frame + 1, WgImageFrames(image));
		lua_pop(L, 1);
	}
	image = WgImageFrame(image, c->frame);
	WgImageSize(image, w, h);
	if (!table) return image;
	lua_getfield(L, i, "part");
	if (!lua_isnil(L, -1))
	{
		luaL_checktype(L, -1, LUA_TTABLE);
		for (k = 0; k < 4; k++)
		{
			lua_rawgeti(L, -1, k + 1);
			if (!lua_isnumber(L, -1)) luaL_argerror(L, i, "part is { left, top, width, height }");
			c->part[k] = (int)max(-1, min(lua_tonumber(L, -1), 5000));
			lua_pop(L, 1);
		}
		if (c->part[0] < 0 || c->part[1] < 0 || c->part[2] < 1 || c->part[3] < 1 || c->part[0] + c->part[2] > *w || c->part[1] + c->part[3] > *h)
			luaL_error(L, "that part is not in the picture, which is %d x %d", *w, *h);
		*w = c->part[2];
		*h = c->part[3];
	}
	lua_pop(L, 1);
	return image;
}

/* TA.DrawImage(image, x, y [, w, h [, opacity or { opacity, frame, part, enlarge, shrink }]]) */
static int T_DrawImage(lua_State *L)
{
	Widget *w = Self(L);
	Command c = *Add(L, C_IMAGE);
	const int image = (int)luaL_checkinteger(L, 1);
	c.n = image;
	const int options = lua_istable(L, 6);
	double opacity = 1;
	if (options)
	{
		lua_getfield(L, 6, "opacity");
		if (!lua_isnil(L, -1)) opacity = luaL_checknumber(L, -1);
		lua_pop(L, 1);
		c.how = Resizing(L, 6);
	}
	else opacity = luaL_optnumber(L, 6, 1);
	c.m = (int)(max(0, min(opacity, 1)) * 255);
	if (image > 0 && image <= w->imageCount)
	{
		Choose(L, w->images[image - 1], options ? 6 : 0, &c, &c.w, &c.h);
		if (!lua_isnoneornil(L, 4)) { c.w = Int(L, 4); c.h = Int(L, 5); }
	}
	else
	{
		WgPixels p;
		if (image == IMAGE_MEGAMAP && lua_isnoneornil(L, 4) && G->megamapPixels(w->megaW, w->megaH, &p))
		{   /* at its own size */
			c.w = (int)(p.w / s_scale + 0.5);
			c.h = (int)(p.h / s_scale + 0.5);
		}
		else { c.w = Int(L, 4); c.h = Int(L, 5); }
		if (image == IMAGE_MINIMAP) c.kind = C_MINIMAP;
		else if (image == IMAGE_MEGAMAP) c.kind = C_MEGAMAP;
		else if (image < IMAGE_BUTTON)
		{
			c.kind = C_BUTTON;
			c.n = IMAGE_BUTTON - image;
			lua_getfield(L, LUA_REGISTRYINDEX, "buttons");
			lua_rawgeti(L, -1, c.n);
			c.text = Keep(L, luaL_optstring(L, -1, ""));
		}
		else return luaL_argerror(L, 1, "not an image");
	}
	Place(&c, Int(L, 2), Int(L, 3), c.w, c.h);
	w->commands[w->commandCount++] = c;
	return 0;
}

/* TA.DrawAnimation(image, x, y [, { time, loop, scale, opacity, enlarge, shrink }]): the frame for that time, its point
   on x, y. False when it is over. */
static int T_DrawAnimation(lua_State *L)
{
	Widget *w = Self(L);
	Command c = *Add(L, C_IMAGE);
	const int image = (int)luaL_checkinteger(L, 1);
	double time = s_now, scale = 1, opacity = 1;
	int loop = 1, iw, ih, px, py;
	if (image < 1 || image > w->imageCount) return luaL_argerror(L, 1, "not an image of the widget's own");
	if (!lua_isnoneornil(L, 4))
	{
		luaL_checktype(L, 4, LUA_TTABLE);
		lua_getfield(L, 4, "time");
		if (!lua_isnil(L, -1)) time = luaL_checknumber(L, -1);
		if (!(time > -1e9 && time < 1e9)) return luaL_argerror(L, 4, "time is in seconds");
		lua_getfield(L, 4, "loop");
		loop = lua_isnil(L, -1) || lua_toboolean(L, -1);
		lua_getfield(L, 4, "scale");
		if (!lua_isnil(L, -1)) scale = luaL_checknumber(L, -1);
		if (!(scale >= 0.01 && scale <= 100)) return luaL_argerror(L, 4, "scale is from 0.01 to 100");
		lua_getfield(L, 4, "opacity");
		if (!lua_isnil(L, -1)) opacity = luaL_checknumber(L, -1);
		c.how = Resizing(L, 4);
	}
	c.frame = WgImageFrameAt(w->images[image - 1], time, loop);
	if (c.frame >= 0)
	{
		WgImage *m = WgImageFrame(w->images[image - 1], c.frame);
		WgImageSize(m, &iw, &ih);
		WgImagePoint(m, &px, &py);
		scale *= s_scale;
		c.n = image;
		c.m = (int)(max(0, min(opacity, 1)) * 255);
		c.x = Px(Int(L, 2)) - (int)floor(px * scale + 0.5);
		c.y = Px(Int(L, 3)) - (int)floor(py * scale + 0.5);
		c.w = max(1, (int)(iw * scale + 0.5));
		c.h = max(1, (int)(ih * scale + 0.5));
		w->commands[w->commandCount++] = c;
	}
	lua_pushboolean(L, c.frame >= 0);
	return 1;
}

/* TA.ImageSize(image [, frame]): w, h, frames, and the point of it TA puts where it draws. */
static int T_ImageSize(lua_State *L)
{
	const Widget *w = Self(L);
	const int image = (int)luaL_checkinteger(L, 1), frame = (int)luaL_optinteger(L, 2, 1);
	WgImage *m;
	int a, b;
	if (image == IMAGE_MEGAMAP)
	{
		WgPixels p;
		if (!G->megamapPixels(w->megaW, w->megaH, &p)) return 0;
		PushPlace(L, p.w);
		PushPlace(L, p.h);
		lua_pushinteger(L, 1);
		return 3;
	}
	if (image < 1 || image > w->imageCount) return luaL_argerror(L, 1, "not an image of the widget's own");
	m = w->images[image - 1];
	lua_settop(L, 0);
	if (frame < 1 || frame > WgImageFrames(m)) return luaL_error(L, "frame %d of a picture with %d", frame, WgImageFrames(m));
	WgImageSize(WgImageFrame(m, frame - 1), &a, &b);
	lua_pushinteger(L, a);
	lua_pushinteger(L, b);
	lua_pushinteger(L, WgImageFrames(m));
	WgImagePoint(WgImageFrame(m, frame - 1), &a, &b);
	lua_pushinteger(L, a);
	lua_pushinteger(L, b);
	return 5;
}

/* TA.DrawPanel(image, x, y, w, h [, { border = 12 or { left, top, right, bottom }, tile, scale, opacity, frame, part, enlarge, shrink }]) */
static int T_DrawPanel(lua_State *L)
{
	Widget *w = Self(L);
	Command c = *Add(L, C_PANEL);
	const int image = (int)luaL_checkinteger(L, 1);
	double opacity = 1;
	int i, iw, ih;
	if (image < 1 || image > w->imageCount) return luaL_argerror(L, 1, "not an image of the widget's own");
	c.n = image;
	c.scale = 1;
	Choose(L, w->images[image - 1], 6, &c, &iw, &ih);
	for (i = 0; i < 4; i++) c.border[i] = (short)((i & 1 ? ih : iw) / 3);
	if (!lua_isnoneornil(L, 6))
	{
		luaL_checktype(L, 6, LUA_TTABLE);
		lua_getfield(L, 6, "border");
		if (!lua_isnil(L, -1))
			for (i = 0; i < 4; i++)
			{
				const int table = lua_istable(L, -1);
				double b;
				if (table) lua_rawgeti(L, -1, i + 1);
				if (!lua_isnumber(L, -1)) return luaL_argerror(L, 6, "border is a number, or four: left, top, right, bottom");
				b = lua_tonumber(L, -1);
				if (!(b >= 0 && b <= 4096)) return luaL_argerror(L, 6, "border is from 0 to the size of the picture");
				c.border[i] = (short)b;
				if (table) lua_pop(L, 1);
			}
		lua_getfield(L, 6, "scale");
		if (!lua_isnil(L, -1)) c.scale = luaL_checknumber(L, -1);
		if (!(c.scale >= 0.01 && c.scale <= 100)) return luaL_argerror(L, 6, "scale is from 0.01 to 100");
		lua_getfield(L, 6, "opacity");
		if (!lua_isnil(L, -1)) opacity = luaL_checknumber(L, -1);
		lua_getfield(L, 6, "tile");
		c.tile = lua_toboolean(L, -1);
		c.how = Resizing(L, 6);
	}
	if (c.border[0] + c.border[2] >= iw || c.border[1] + c.border[3] >= ih)
		return luaL_error(L, "the borders leave nothing of the picture, which is %d x %d", iw, ih);
	c.scale *= s_scale;
	c.m = (int)(max(0, min(opacity, 1)) * 255);
	Place(&c, Int(L, 2), Int(L, 3), Int(L, 4), Int(L, 5));
	w->commands[w->commandCount++] = c;
	return 0;
}

static int T_DrawCameraBox(lua_State *L)
{
	Command c = *Add(L, C_CAMERA);
	Place(&c, Int(L, 1), Int(L, 2), Int(L, 3), Int(L, 4));
	c.n = max(1, Px(1));
	c.color = ToColor(L, 5, luaL_optnumber(L, 5, 0xFFFFFF));
	Self(L)->commands[Self(L)->commandCount++] = c;
	return 0;
}

static int AddArea(lua_State *L, int kind, int first, int button, const char *name)
{
	Command c = *Add(L, C_AREA);
	c.area = (unsigned char)kind;
	Place(&c, Int(L, first), Int(L, first + 1), Int(L, first + 2), Int(L, first + 3));
	c.n = button;
	if (name) c.text = Keep(L, name);
	Self(L)->commands[Self(L)->commandCount++] = c;
	return 0;
}
static int T_CoverArea(lua_State *L) { return AddArea(L, WG_AREA_COVER, 1, 0, NULL); }
static int T_MinimapArea(lua_State *L) { return AddArea(L, WG_AREA_MINIMAP, 1, 0, NULL); }
static int T_ButtonArea(lua_State *L)
{
	char name[20];
	const int id = ButtonId(L, 1, name);
	return AddArea(L, id >= WG_MENU_ID ? AREA_MENU : WG_AREA_BUTTON, 2, id, name);
}

static int T_MinimapImage(lua_State *L) { lua_pushinteger(L, IMAGE_MINIMAP); return 1; }
/* TA.MegamapImage(w, h): the megamap's picture, made for that room on the screen */
static int T_MegamapImage(lua_State *L)
{
	Widget *w = Self(L);
	WgPixels p;
	const int pw = (int)(luaL_checknumber(L, 1) * s_scale + 0.5), ph = (int)(luaL_checknumber(L, 2) * s_scale + 0.5);
	if (!G->megamapPixels(pw, ph, &p)) return 0;
	w->megaW = pw;
	w->megaH = ph;
	lua_pushinteger(L, IMAGE_MEGAMAP);
	return 1;
}
static int T_MinimapSize(lua_State *L)
{
	WgPixels p;
	if (!G->minimapPixels(&p)) return 0;
	lua_pushinteger(L, p.w);
	lua_pushinteger(L, p.h);
	return 2;
}
static WgButton s_buttons[256];

static int T_ButtonImage(lua_State *L)
{
	char name[20];
	int id = ButtonId(L, 1, name);
	if (id >= WG_MENU_ID)
	{   /* TA has drawn it only if it is on the page it shows */
		char panel[32];
		int i = G->buttons(s_buttons, 256, panel, sizeof panel);
		while (--i >= 0 && (s_buttons[i].kind != WG_BUTTON_BUILD || _stricmp(s_buttons[i].name, name))) {}
		if (i < 0) return 0;
		id = s_buttons[i].id;
	}
	lua_getfield(L, LUA_REGISTRYINDEX, "buttons");
	lua_pushstring(L, name);
	lua_rawseti(L, -2, id);
	lua_pushinteger(L, IMAGE_BUTTON - id);
	return 1;
}

static int KeepImage(Widget *w, WgImage *image, const char *name)
{
	if (w->imageCount == MAX_IMAGES || w->imageMemory + WgImageMemory(image) > MEMORY_LIMIT) { WgImageFree(image); return 0; }
	w->imageMemory += WgImageMemory(image);
	w->images[w->imageCount] = image;
	w->imageNames[w->imageCount] = _strdup(name);
	return ++w->imageCount;
}

static int FindImage(const Widget *w, const char *name)
{
	int i;
	for (i = 0; i < w->imageCount; i++)
		if (w->imageNames[i] && !strcmp(w->imageNames[i], name)) return i + 1;
	return 0;
}

static WgImage *LoadSprite(Widget *w, const char *path, const char *sprite, GafFile **file, const char **why);

static int T_UnitImage(lua_State *L)
{
	Widget *w = Self(L);
	char name[40], missing[40], path[MAX_PATH];
	int id;
	WgImage *image;
	_snprintf(name, sizeof name, "*%.31s", luaL_checkstring(L, 1));
	name[sizeof name - 1] = 0;
	_snprintf(missing, sizeof missing, "|%s|", name + 1);
	missing[sizeof missing - 1] = 0;
	id = FindImage(w, name);
	if (s_now - w->noPictureAt > 1) w->noPicture[0] = 0, w->noPictureAt = s_now;
	if (!id && strstr(w->noPicture, missing)) return 0;     /* found nothing lately: no reading the files each draw */
	if (!id && G->unitSprite && G->unitSprite(name + 1, path, sizeof path))
	{   /* the picture TA's own menu has for it, which some mods paint anew */
		GafFile *from = NULL;
		const char *why;
		if ((image = LoadSprite(w, path, name + 1, &from, &why)) != NULL && (id = KeepImage(w, image, name)) != 0)
			w->gafs[id - 1] = from;
		else if (image)
			LeaveGaf(from);
	}
	if (!id && (image = G->unitPicture(name + 1)) != NULL) id = KeepImage(w, image, name);
	if (!id && strlen(w->noPicture) + strlen(missing) < sizeof w->noPicture)
		strcat(w->noPicture, missing + (w->noPicture[0] != 0));     /* the lists share their bars */
	if (!id) return 0;
	lua_pushinteger(L, id);
	return 1;
}

static int T_Color(lua_State *L)
{
	const int r = (int)luaL_checknumber(L, 1), g = (int)luaL_checknumber(L, 2), b = (int)luaL_checknumber(L, 3);
	const double a = luaL_optnumber(L, 4, 1);
	const unsigned alpha = (unsigned)max(1, min((int)(a * 255 + 0.5), 255));
	lua_pushnumber(L, (double)(alpha << 24 | (unsigned)(r & 255) << 16 | (g & 255) << 8 | (b & 255)));
	return 1;
}

static int T_Inside(lua_State *L)
{
	const double px = luaL_checknumber(L, 1), py = luaL_checknumber(L, 2), x = luaL_checknumber(L, 3), y = luaL_checknumber(L, 4);
	lua_pushboolean(L, px >= x && py >= y && px < x + luaL_checknumber(L, 5) && py < y + luaL_checknumber(L, 6));
	return 1;
}

static int T_ScreenSize(lua_State *L) { PushPlace(L, s_screenW); PushPlace(L, s_screenH); return 2; }
static int T_Scale(lua_State *L) { lua_pushnumber(L, s_scale); return 1; }
static int T_GameTime(lua_State *L) { lua_pushnumber(L, G->gameTime()); return 1; }
static int T_Paused(lua_State *L) { lua_pushboolean(L, G->paused()); return 1; }
static int T_FrameRate(lua_State *L) { lua_pushnumber(L, s_frameRate); return 1; }
static int T_Time(lua_State *L) { lua_pushnumber(L, s_now); return 1; }
static int T_ClockTime(lua_State *L)
{
	SYSTEMTIME t;
	GetLocalTime(&t);
	lua_pushinteger(L, t.wHour);
	lua_pushinteger(L, t.wMinute);
	lua_pushinteger(L, t.wSecond);
	return 3;
}
static int T_MousePosition(lua_State *L)
{
	int x, y;
	G->mousePosition(&x, &y);
	PushPlace(L, x);
	PushPlace(L, y);
	return 2;
}
static int PartsOf(lua_State *L, const char *name);
static int T_OriginalArea(lua_State *L)
{
	WgRect r;
	if (!G->originalArea(PartsOf(L, luaL_checkstring(L, 1)), &r)) return 0;
	PushPlace(L, r.x);
	PushPlace(L, r.y);
	PushPlace(L, r.w);
	PushPlace(L, r.h);
	return 4;
}
/* TA's own part, or all that the widget in its place covered when it last drew */
static int T_PartArea(lua_State *L)
{
	const int part = PartsOf(L, luaL_checkstring(L, 1));
	int i, j, left = INT_MAX, top = INT_MAX, right = INT_MIN, bottom = INT_MIN;
	for (i = 0; i < s_count; i++)
	{
		const Widget *w = s_widgets[i];
		if (w->state != WG_RUNNING || !w->ready || !(w->parts & part)) continue;
		for (j = 0; j < w->commandCount; j++)
		{
			const Command *c = &w->commands[j];
			if (c->kind != C_AREA) continue;
			left = min(left, c->x);
			top = min(top, c->y);
			right = max(right, c->x + c->w);
			bottom = max(bottom, c->y + c->h);
		}
	}
	if (right <= left) return T_OriginalArea(L);
	PushPlace(L, left);
	PushPlace(L, top);
	PushPlace(L, right - left);
	PushPlace(L, bottom - top);
	return 4;
}
static int T_Redraw(lua_State *L) { Self(L)->redraw = 1; return 0; }

static void Number(lua_State *L, const char *name, double v) { lua_pushnumber(L, v); lua_setfield(L, -2, name); }
static void Text(lua_State *L, const char *name, const char *v) { if (*v) { lua_pushstring(L, v); lua_setfield(L, -2, name); } }
/* A unit's unique name, always in capitals: the game's files do not agree on that, and Lua tells them apart. */
static void Name(lua_State *L, const char *name, const char *v)
{
	char upper[32];
	Copy(upper, sizeof upper, v);
	Text(L, name, CharUpperA(upper));
}
static void Bool(lua_State *L, const char *name, int v) { lua_pushboolean(L, v); lua_setfield(L, -2, name); }

static void PushResource(lua_State *L, const char *name, const WgResource *r, int rates)
{
	lua_createtable(L, 0, 4);
	Number(L, "stored", r->stored);
	Number(L, "storage", r->storage);
	if (rates)
	{
		Number(L, "income", r->income);
		Number(L, "use", r->use);
	}
	lua_setfield(L, -2, name);
}
static int T_Resources(lua_State *L)
{
	WgResource metal, energy;
	if (!G->resources(&metal, &energy)) return 0;
	lua_createtable(L, 0, 2);
	PushResource(L, "metal", &metal, 1);
	PushResource(L, "energy", &energy, 1);
	return 1;
}

static void PushPlayer(lua_State *L, const WgPlayer *p)
{
	static const char *const relations[] = { "", "me", "ally", "enemy" };
	lua_createtable(L, 0, 12);
	Number(L, "id", p->id);
	lua_pushstring(L, p->name);
	lua_setfield(L, -2, "name");
	Text(L, "relation", relations[p->relation & 3]);
	Number(L, "color", p->color);
	Text(L, "side", p->side);
	Name(L, "prefix", p->prefix);
	Bool(L, "ai", p->ai);
	Bool(L, "alive", p->alive);
	Number(L, "kills", p->kills);
	Number(L, "losses", p->losses);
	if (p->seesEconomy)
	{
		PushResource(L, "metal", &p->metal, p->knowsRates);
		PushResource(L, "energy", &p->energy, p->knowsRates);
	}
}
static int Players(WgPlayer *players)
{
	memset(players, 0, WG_MAX_PLAYERS * sizeof *players);
	return G->players(players, WG_MAX_PLAYERS);
}
static int T_Players(lua_State *L)
{
	WgPlayer players[WG_MAX_PLAYERS];
	const int n = Players(players);
	int i, at = 0;
	lua_createtable(L, n, 0);
	for (i = 0; i < n; i++)
		if (!players[i].notInGame) { PushPlayer(L, &players[i]); lua_rawseti(L, -2, ++at); }
	return 1;
}
static int T_Player(lua_State *L)
{
	WgPlayer players[WG_MAX_PLAYERS];
	const double id = luaL_checknumber(L, 1);
	const int n = Players(players);
	int i;
	for (i = 0; i < n; i++)
		if (players[i].id == id) { PushPlayer(L, &players[i]); return 1; }
	return 0;
}
static int T_Me(lua_State *L)
{
	WgPlayer players[WG_MAX_PLAYERS];
	const int n = Players(players);
	int i;
	for (i = 0; i < n; i++)
		if (players[i].relation == WG_ME) { PushPlayer(L, &players[i]); return 1; }
	return 0;
}

static void PushUnit(lua_State *L, const WgUnit *u)
{
	lua_createtable(L, 0, 15);
	Number(L, "id", u->id);
	if (u->player) Number(L, "player", u->player);
	Name(L, "name", u->name);
	Text(L, "title", u->title);
	Text(L, "owner", u->owner);
	Bool(L, "mine", u->mine);
	if (u->seesHealth)
	{
		Number(L, "health", u->health);
		Number(L, "maxHealth", u->maxHealth);
	}
	if (u->seesEconomy)
	{
		Number(L, "kills", u->kills);
		Number(L, "metalMake", u->metalMake);
		Number(L, "metalUse", u->metalUse);
		Number(L, "energyMake", u->energyMake);
		Number(L, "energyUse", u->energyUse);
		Name(L, "building", u->building);
		if (*u->building) Number(L, "buildDone", u->buildDone);
	}
}
static int T_UnitUnderMouse(lua_State *L)
{
	WgUnit u;
	memset(&u, 0, sizeof u);
	if (!G->unitUnderMouse(&u)) return 0;
	PushUnit(L, &u);
	return 1;
}
static int T_UnitArea(lua_State *L)
{
	WgRect r;
	int id;
	luaL_checktype(L, 1, LUA_TTABLE);
	lua_getfield(L, 1, "id");
	if (!lua_isnumber(L, -1)) return luaL_argerror(L, 1, "not a unit");
	id = (int)lua_tointeger(L, -1);
	if (!G->unitArea(id, &r)) return 0;
	PushPlace(L, r.x);
	PushPlace(L, r.y);
	PushPlace(L, r.w);
	PushPlace(L, r.h);
	return 4;
}
static int T_FeatureUnderMouse(lua_State *L)
{
	WgFeature f;
	memset(&f, 0, sizeof f);
	if (!G->featureUnderMouse(&f)) return 0;
	lua_createtable(L, 0, 5);
	Name(L, "name", f.name);
	Text(L, "title", f.title);
	Bool(L, "reclaimable", f.reclaimable);
	if (f.hasValue)
	{
		Number(L, "metal", f.metal);
		Number(L, "energy", f.energy);
	}
	return 1;
}
static int T_SelectedUnits(lua_State *L)
{
	static WgUnit units[500];
	const int n = G->selectedUnits(units, 500);
	int i;
	lua_createtable(L, n, 0);
	for (i = 0; i < n; i++) { PushUnit(L, &units[i]); lua_rawseti(L, -2, i + 1); }
	return 1;
}
/* ---- TA.UnitInfo: what the mod's files say of a unit, and what a filter can ask for */

enum { K_NAME, K_TEXT, K_INT, K_DOUBLE, K_BOOL, K_MAKES };
static const struct InfoField { const char *name; int kind; size_t at; } INFO_FIELDS[] = {
#define FIELD(name, kind) { #name, kind, offsetof(WgUnitInfo, name) }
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

static const char *TextOf(const struct InfoField *f, const WgUnitInfo *t) { return (const char *)t + f->at; }
static double NumberOf(const struct InfoField *f, WgUnitInfo *t)
{
	if (f->kind == K_MAKES && t->makes < 0) t->makes = G->builds(t->name, NULL);
	return f->kind == K_DOUBLE ? *(const double *)((const char *)t + f->at) : *(const int *)((const char *)t + f->at);
}

static void PushInfo(lua_State *L, WgUnitInfo *t)
{
	int i;
	lua_createtable(L, 0, INFO_FIELD_COUNT);
	for (i = 0; i < INFO_FIELD_COUNT; i++)
	{
		const struct InfoField *f = &INFO_FIELDS[i];
		if (f->kind == K_NAME) Name(L, f->name, TextOf(f, t));
		else if (f->kind == K_TEXT) Text(L, f->name, TextOf(f, t));
		else if (f->kind == K_BOOL) Bool(L, f->name, NumberOf(f, t) != 0);
		else Number(L, f->name, NumberOf(f, t));
	}
}

static int IsList(lua_State *L, int i) { return lua_istable(L, i) && lua_objlen(L, i) > 0; }

/* One value a criterion names: a text, or a number to equal. */
static int Equals(lua_State *L, const char *name, const struct InfoField *f, WgUnitInfo *t)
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
	return builtBy ? G->builds(lua_tostring(L, -1), t->name) : G->builds(t->name, lua_tostring(L, -1));
}

static int Within(lua_State *L, const char *name, const struct InfoField *f, WgUnitInfo *t)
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
   what is not, and the widget's own test last. */
static int Fits(lua_State *L, int i, WgUnitInfo *t, int depth)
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

typedef struct FoundInfo { WgUnitInfo info; int order; } FoundInfo;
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

/* TA.UnitInfo(filter [, "range" or "-range"]) */
static int AllInfo(lua_State *L)
{
	const int count = G->infoCount();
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
		if (G->infoAt(i, &found[n].info) && Fits(L, 1, &found[n].info, 0)) n++;
	}
	s_sortBy = by;
	s_sortDown = down;
	if (by) qsort(found, n, sizeof *found, BySort);
	lua_createtable(L, n, 0);
	for (i = 0; i < n; i++) { PushInfo(L, &found[i].info); lua_rawseti(L, -2, i + 1); }
	return 1;
}

/* TA.UnitInfo(name [, filter]): that unit's, or nothing. With a filter first, a list of all that fit. */
static int T_UnitInfo(lua_State *L)
{
	WgUnitInfo t;
	const int filtered = !lua_isnoneornil(L, 2);
	if (lua_istable(L, 1)) return AllInfo(L);
	if (!lua_isstring(L, 1)) return luaL_argerror(L, 1, "a unit's name or a filter is needed");
	if (filtered)
	{
		luaL_checktype(L, 2, LUA_TTABLE);
		Fits(L, 2, NULL, 0);
	}
	memset(&t, 0, sizeof t);
	if (!G->unitInfo(lua_tostring(L, 1), &t) || (filtered && !Fits(L, 2, &t, 0))) return 0;
	PushInfo(L, &t);
	return 1;
}

static void PushButton(lua_State *L, const WgButton *b)
{
	static const char *const kinds[] = { "other", "build", "order", "page" };
	char key[2] = { 0, 0 };
	key[0] = (char)b->key;
	lua_createtable(L, 0, 14);
	Number(L, "id", b->id);
	Text(L, "kind", kinds[b->kind]);
	Text(L, "name", b->name);
	Text(L, "text", b->text);
	Text(L, "help", b->help);
	Name(L, "unit", b->unit);
	Text(L, "key", key);
	Bool(L, "disabled", b->disabled);
	Bool(L, "held", b->held);
	Number(L, "queued", b->queued);
	if (b->id >= WG_MENU_ID) Number(L, "page", b->page);
	Number(L, "x", b->x);
	Number(L, "y", b->y);
	Number(L, "w", b->w);
	Number(L, "h", b->h);
}

static int T_PanelButtons(lua_State *L)
{
	char panel[32] = "";
	const int n = G->buttons(s_buttons, 256, panel, sizeof panel);
	int i;
	lua_createtable(L, n, 0);
	for (i = 0; i < n; i++)
	{
		PushButton(L, &s_buttons[i]);
		lua_rawseti(L, -2, i + 1);
	}
	lua_pushstring(L, panel);
	return 2;
}

static int T_BuildMenu(lua_State *L)
{
	int whole = 1, i;
	const int n = G->buildMenu(s_buttons, 256, &whole);
	lua_createtable(L, n, 0);
	for (i = 0; i < n; i++)
	{
		PushButton(L, &s_buttons[i]);
		lua_rawseti(L, -2, i + 1);
	}
	lua_pushboolean(L, whole);
	return 2;
}

static int T_KeepOrders(lua_State *L)
{
	if (!s_drawing) return luaL_error(L, "TA.KeepOrders belongs in Draw");
	Self(L)->keepsOrders = 1;
	lua_pushboolean(L, G->hasOrders());
	return 1;
}

/* What a widget has put under a point, other than a cover. */
static const Command *AreaAt(const Widget *w, int x, int y)
{
	int i;
	for (i = w->commandCount - 1; i >= 0; i--)
	{
		const Command *c = &w->commands[i];
		if (c->kind == C_AREA && c->area != WG_AREA_COVER && x >= c->x && y >= c->y && x < c->x + c->w && y < c->y + c->h) return c;
	}
	return NULL;
}

/* on TA's panel, or on an area a widget gave to the button */
static int T_ButtonUnderMouse(lua_State *L)
{
	char name[20], panel[32];
	int id = G->hoveredButton(name, sizeof name), i, n, x, y;
	G->mousePosition(&x, &y);
	for (i = s_count - 1; i >= 0; i--)
	{
		const Command *c = s_widgets[i]->state == WG_RUNNING && s_widgets[i]->ready ? AreaAt(s_widgets[i], x, y) : NULL;
		if (!c) continue;
		if (c->area == AREA_MENU) id = c->n;
		break;
	}
	if (!id) return 0;
	n = id >= WG_MENU_ID ? G->buildMenu(s_buttons, 256, &i) : G->buttons(s_buttons, 256, panel, sizeof panel);
	for (i = 0; i < n; i++)
		if (s_buttons[i].id == id) { PushButton(L, &s_buttons[i]); return 1; }
	return 0;
}

static int T_PressButton(lua_State *L)
{
	char name[20];
	const int id = ButtonId(L, 1, name), right = lua_toboolean(L, 2);
	if (!s_mayPress) return luaL_error(L, "a button can be pressed once for one key or click of the player, inside KeyDown or MouseDown");
	s_mayPress = 0;
	if (id >= WG_MENU_ID) { s_menuPress = id; s_menuRight = right; }
	else G->pressButton(id, name, right);
	return 0;
}

static const char *SaveName(lua_State *L)
{
	const char *key = luaL_checkstring(L, 1);
	if (!*key || strlen(key) > 60 || strspn(key, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_. -") != strlen(key))
		luaL_argerror(L, 1, "the name of a saved value is 1 to 60 letters, digits, spaces, dots, - and _");
	if (!_stricmp(key, "enabled")) luaL_argerror(L, 1, "the HUD settings keep whether the widget is on as \"enabled\"");
	return key;
}

static int T_Save(lua_State *L)
{
	char value[1024];
	const char *key = SaveName(L);
	size_t len;
	switch (lua_type(L, 2))
	{
	case LUA_TNIL: value[0] = 0; break;
	case LUA_TBOOLEAN: _snprintf(value, sizeof value, "b%d", lua_toboolean(L, 2)); break;
	case LUA_TNUMBER: _snprintf(value, sizeof value, "n%.14g", lua_tonumber(L, 2)); break;
	case LUA_TSTRING:
		lua_tolstring(L, 2, &len);
		if (len > 1000 || strlen(lua_tostring(L, 2)) != len || strpbrk(lua_tostring(L, 2), "\r\n"))
			return luaL_argerror(L, 2, "a saved text is one line of at most 1000 letters");
		_snprintf(value, sizeof value, "s%s", lua_tostring(L, 2));
		break;
	default: return luaL_argerror(L, 2, "only texts, numbers, true, false and nil can be saved");
	}
	G->save(Self(L)->file, key, value);
	return 0;
}
static int T_Load(lua_State *L)
{
	char value[1024];
	if (!G->load(Self(L)->file, SaveName(L), value, sizeof value) || !value[0]) { lua_settop(L, 2); return 1; }
	if (value[0] == 'n') lua_pushnumber(L, atof(value + 1));
	else if (value[0] == 'b') lua_pushboolean(L, value[1] == '1');
	else lua_pushstring(L, value + 1);
	return 1;
}

static int T_Log(lua_State *L)
{
	const int n = lua_gettop(L);
	int i;
	lua_getglobal(L, "tostring");
	lua_pushliteral(L, "");
	for (i = 1; i <= n; i++)
	{
		lua_pushvalue(L, n + 1);
		lua_pushvalue(L, i);
		lua_call(L, 1, 1);
		if (!lua_isstring(L, -1)) lua_pop(L, 1), lua_pushliteral(L, "?");
		if (i > 1) lua_pushliteral(L, " "), lua_insert(L, -2);
		lua_concat(L, i > 1 ? 3 : 2);
	}
	Log("[Widgets] %s: %s", Self(L)->name[0] ? Self(L)->name : Self(L)->file, lua_tostring(L, -1));
	return 0;
}

/* text only, never bytecode; the @ makes messages say "widgets/x.lua:12" */
static int LoadText(lua_State *L, const void *data, size_t size, const char *path)
{
	char chunk[MAX_PATH + 2];
	_snprintf(chunk, sizeof chunk - 1, "@%s", path);
	chunk[sizeof chunk - 1] = 0;
	return luaL_loadbufferx(L, (const char *)data, size, chunk, "t");
}

/* Runs another file of the widgets folder in this widget; it may return something. */
static int T_Include(lua_State *L)
{
	const char *path = luaL_checkstring(L, 1);
	size_t size = 0;
	void *data;
	int bad;
	if (_strnicmp(path, "widgets/", 8) || strstr(path, "..") || strchr(path, ':')) return luaL_argerror(L, 1, "only files under widgets/ can be read");
	data = G->read(path, &size);
	if (!data) return luaL_error(L, "there is no %s", path);
	bad = LoadText(L, data, size, path);
	G->release(data);
	if (bad) return lua_error(L);
	lua_call(L, 0, 1);
	return 1;
}

/* ---- TA.Widget: the file's one description of itself */

static int PartsOf(lua_State *L, const char *name)
{
	static const struct { const char *name; int parts; } names[] = {
		{ "minimap", WG_MINIMAP }, { "sidepanel", WG_SIDEPANEL }, { "topbar", WG_TOPBAR }, { "bottombar", WG_BOTTOMBAR },
		{ "left", WG_MINIMAP | WG_SIDEPANEL }, { "top", WG_TOPBAR }, { "bottom", WG_BOTTOMBAR } };
	int i;
	for (i = 0; i < 7; i++)
		if (!strcmp(name, names[i].name)) return names[i].parts;
	return luaL_error(L, "there is no part \"%s\"", name);
}

static void CopyField(lua_State *L, const char *field, char *to, size_t size)
{
	lua_getfield(L, 1, field);
	if (lua_isstring(L, -1)) Copy(to, size, lua_tostring(L, -1));
	lua_pop(L, 1);
}

static int EndsWith(const char *s, const char *end)
{
	const size_t a = strlen(s), b = strlen(end);
	return a >= b && !_stricmp(s + a - b, end);
}

/* The game's copies, asked for again: one that is gone, or not there yet, is not read. */
static void LookAtGafs(void)
{
	GafFile *f;
	for (f = s_gafs; f; f = f->next)
	{
		if (f->own) continue;
		f->gaf.data = G->loadedGaf(f->path, &f->gaf.size);
		f->gaf.base = (unsigned)(size_t)f->gaf.data;
	}
}

static WgImage *LoadSprite(Widget *w, const char *path, const char *sprite, GafFile **file, const char **why)
{
	GafFile *f;
	WgImage *image;
	int own;
	for (own = 0; own < 2; own++)
	{   /* the game's copy first. Ours if it has none, or one whose frames it has spoiled */
		for (f = s_gafs; f && (!f->own != !own || _stricmp(f->path, path)); f = f->next) {}
		if (f) f->users++;
		else
		{
			WgGaf gaf = { NULL, 0, 0 };
			gaf.data = G->loadedGaf(path, &gaf.size);
			gaf.base = (unsigned)(size_t)gaf.data;
			if (!gaf.size) { *why = "it is not there"; return NULL; }
			if (!own && !gaf.data) continue;
			if (own)
			{
				*why = "the game has not loaded that file, and it is too large to load here";
				if (w->imageMemory + gaf.size > MEMORY_LIMIT) return NULL;
				*why = "it cannot be read";
				if (!(gaf.data = G->read(path, &gaf.size))) return NULL;
				gaf.base = 0;
			}
			f = (GafFile *)calloc(1, sizeof *f);
			if (!f) { if (own) G->release((void *)gaf.data); return NULL; }
			Copy(f->path, sizeof f->path, path);
			f->gaf = gaf;
			f->own = own ? (void *)gaf.data : NULL;
			f->users = 1;
			f->next = s_gafs;
			s_gafs = f;
			if (own) w->imageMemory += gaf.size;
			Log("[Widgets] %s, %u kB: %s", path, (unsigned)(gaf.size / 1024), own ? "loaded for the widgets" : "the game's own copy");
		}
		if ((image = WgImageFromGaf(&f->gaf, sprite, why)) != NULL) { *file = f; return image; }
		LeaveGaf(f);
	}
	return NULL;
}

/* PNG, PCX, or one sprite of a GAF: "anims/commongui.gaf:ARMSTOP". */
static WgImage *LoadImageFile(Widget *w, const char *path, GafFile **from, const char **why)
{
	char file[MAX_PATH];
	const char *sprite = strrchr(path, ':');
	size_t size = 0;
	WgImage *image;
	void *data;
	Copy(file, sizeof file, path);
	if (sprite && sprite - path < (int)sizeof file) file[sprite++ - path] = 0;
	else sprite = "";
	if (*sprite && !EndsWith(file, ".gaf")) { *why = "only a .gaf file has sprites to name"; return NULL; }
	if (EndsWith(file, ".gaf")) return LoadSprite(w, file, sprite, from, why);
	*why = "it is not there";
	if (!(data = G->read(file, &size))) return NULL;
	image = EndsWith(file, ".pcx") ? WgImageFromPcx(data, size, 0, why) : WgImageFromPng(data, size, why);
	G->release(data);
	return image;
}

static int T_Widget(lua_State *L)
{
	Widget *w = Self(L);
	luaL_checktype(L, 1, LUA_TTABLE);
	if (w->self) return luaL_error(L, "TA.Widget can be called once in a file");
	lua_settop(L, 1);
	CopyField(L, "name", w->name, sizeof w->name);
	CopyField(L, "description", w->description, sizeof w->description);
	CopyField(L, "author", w->author, sizeof w->author);
	lua_getfield(L, 1, "layer");
	w->layer = (int)luaL_optnumber(L, -1, 0);
	lua_getfield(L, 1, "enabled");
	if (w->on < 0) w->on = lua_isnil(L, -1) || lua_toboolean(L, -1);
	lua_getfield(L, 1, "refresh");
	w->refresh = lua_isboolean(L, -1) && !lua_toboolean(L, -1) ? -1 : luaL_optnumber(L, -1, 1.0 / 30);
	lua_settop(L, 1);

	lua_getfield(L, 1, "replaces");
	if (lua_isstring(L, -1)) w->parts = PartsOf(L, lua_tostring(L, -1));
	else if (lua_istable(L, -1))
	{
		int i;
		for (i = 1; ; i++)
		{
			lua_rawgeti(L, -1, i);
			if (lua_isnil(L, -1)) break;
			w->parts |= PartsOf(L, luaL_checkstring(L, -1));
			lua_pop(L, 1);
		}
	}
	lua_settop(L, 1);
	lua_pushvalue(L, 1);
	w->self = luaL_ref(L, LUA_REGISTRYINDEX);
	lua_pushvalue(L, 1);
	return 1;
}

/* images = { name = "widgets/images/x.png" } becomes { name = image }. One missing file and the
   widget does not start. Only for a widget that is on. */
static int LoadFiles(lua_State *L)
{
	Widget *w = Self(L);
	lua_settop(L, 0);
	lua_rawgeti(L, LUA_REGISTRYINDEX, w->self);
	lua_getfield(L, 1, "images");
	if (!lua_isnil(L, 2))
	{
		luaL_checktype(L, 2, LUA_TTABLE);
		lua_newtable(L);
		lua_pushnil(L);
		while (lua_next(L, 2))
		{
			const char *path = luaL_checkstring(L, -1), *why;
			GafFile *from = NULL;
			WgImage *image = LoadImageFile(w, path, &from, &why);
			int id;
			if (!image) return luaL_error(L, "image %s: %s", path, why);
			id = KeepImage(w, image, path);
			if (id) w->gafs[id - 1] = from;
			else LeaveGaf(from);
			if (!id) return luaL_error(L, "image %s: this widget's images take too much memory", path);
			lua_pushvalue(L, -2);
			lua_pushinteger(L, id);
			lua_rawset(L, 3);
			lua_pop(L, 1);
		}
		lua_setfield(L, 1, "images");
	}
	lua_settop(L, 1);
	lua_getfield(L, 1, "fonts");
	if (!lua_isnil(L, 2))
	{
		luaL_checktype(L, 2, LUA_TTABLE);
		lua_pushnil(L);
		while (lua_next(L, 2))
		{
			const char *name = luaL_checkstring(L, -2), *path = luaL_checkstring(L, -1);
			size_t size = 0;
			int i, known = 0;
			void *data;
			for (i = 0; i < w->fontCount; i++) known |= !strcmp(w->fonts[i].name, name);
			if (known) { lua_pop(L, 1); continue; }         /* registered by an earlier load */
			if (w->fontCount == 8) return luaL_error(L, "a widget can have 8 fonts");
			data = G->read(path, &size);
			if (!data) return luaL_error(L, "font %s: it is not there", path);
			w->fonts[w->fontCount].rows = 0;
			if (EndsWith(path, ".fnt")) i = w->fonts[w->fontCount].rows = WgAddFnt(data, size, w->fonts[w->fontCount].face, sizeof w->fonts[0].face);
			else i = WgAddFont(data, size, w->fonts[w->fontCount].face, sizeof w->fonts[0].face);
			G->release(data);
			if (!i) return luaL_error(L, "font %s: not a font that can be used", path);
			Copy(w->fonts[w->fontCount++].name, sizeof w->fonts[0].name, name);
			lua_pop(L, 1);
		}
	}
	return 0;
}

static const luaL_Reg LIBRARY[] = {
	{ "Widget", T_Widget }, { "Include", T_Include }, { "Log", T_Log }, { "Save", T_Save }, { "Load", T_Load },
	{ "Redraw", T_Redraw }, { "Color", T_Color }, { "Inside", T_Inside }, { "ScreenSize", T_ScreenSize }, { "Scale", T_Scale },
	{ "DrawBox", T_DrawBox }, { "DrawLine", T_DrawLine }, { "DrawCircle", T_DrawCircle }, { "DrawText", T_DrawText }, { "TextSize", T_TextSize },
	{ "DrawImage", T_DrawImage }, { "DrawAnimation", T_DrawAnimation }, { "ImageSize", T_ImageSize }, { "DrawPanel", T_DrawPanel }, { "DrawCameraBox", T_DrawCameraBox },
	{ "CoverArea", T_CoverArea }, { "MinimapArea", T_MinimapArea }, { "ButtonArea", T_ButtonArea },
	{ "MinimapImage", T_MinimapImage }, { "MegamapImage", T_MegamapImage }, { "MinimapSize", T_MinimapSize }, { "ButtonImage", T_ButtonImage }, { "UnitImage", T_UnitImage },
	{ "GameTime", T_GameTime }, { "Paused", T_Paused }, { "FrameRate", T_FrameRate }, { "Time", T_Time }, { "ClockTime", T_ClockTime },
	{ "MousePosition", T_MousePosition }, { "OriginalArea", T_OriginalArea }, { "PartArea", T_PartArea }, { "Resources", T_Resources },
	{ "Players", T_Players }, { "Player", T_Player }, { "Me", T_Me }, { "UnitUnderMouse", T_UnitUnderMouse },
	{ "UnitArea", T_UnitArea }, { "FeatureUnderMouse", T_FeatureUnderMouse },
	{ "SelectedUnits", T_SelectedUnits }, { "UnitInfo", T_UnitInfo }, { "PanelButtons", T_PanelButtons },
	{ "ButtonUnderMouse", T_ButtonUnderMouse }, { "PressButton", T_PressButton }, { "BuildMenu", T_BuildMenu }, { "KeepOrders", T_KeepOrders },
	{ NULL, NULL } };

/* ---------------------------------------------------------------------------------- loading */

static int Prepare(lua_State *L)
{
	static const struct { const char *name; lua_CFunction open; } libs[] = {
		{ "", luaopen_base }, { LUA_TABLIBNAME, luaopen_table }, { LUA_STRLIBNAME, luaopen_string },
		{ LUA_MATHLIBNAME, luaopen_math }, { LUA_BITLIBNAME, luaopen_bit }, { LUA_JITLIBNAME, luaopen_jit } };
	/* what could read a file, run bytecode or reach out of the state */
	static const char *const gone[] = { "dofile", "loadfile", "load", "loadstring", "require", "module", "package",
		"jit", "newproxy", "gcinfo", "collectgarbage" };
	int i;
	for (i = 0; i < 6; i++)
	{
		lua_pushcfunction(L, libs[i].open);
		lua_pushstring(L, libs[i].name);
		lua_call(L, 1, 0);
	}
	for (i = 0; i < 11; i++) { lua_pushnil(L); lua_setglobal(L, gone[i]); }
	lua_getglobal(L, "string");
	lua_pushnil(L);
	lua_setfield(L, -2, "dump");
	lua_newtable(L);
	lua_setfield(L, LUA_REGISTRYINDEX, "buttons");
	lua_newtable(L);
	for (i = 0; LIBRARY[i].name; i++) { lua_pushcfunction(L, LIBRARY[i].func); lua_setfield(L, -2, LIBRARY[i].name); }
	lua_setglobal(L, "TA");
	lua_pushcfunction(L, T_Log);
	lua_setglobal(L, "print");
	return 0;
}

/* Reads the file and runs it once, which describes the widget. Start and the images wait. */
static void LoadWidget(Widget *w)
{
	size_t size = 0;
	void *data;
	char saved[8];
	int i, bad;

	Close(w);
	w->self = 0;
	w->parts = w->layer = 0;
	w->why[0] = 0;
	w->refresh = 1.0 / 30;
	w->sizeW = w->sizeH = 0;
	w->on = G->load(w->file, "enabled", saved, sizeof saved) && saved[0] ? saved[0] == '1' : -1;
	Copy(w->name, sizeof w->name, strrchr(w->file, '/') ? strrchr(w->file, '/') + 1 : w->file);
	data = G->read(w->file, &size);
	if (!data) { Fail(w, "loading", "the file cannot be read"); return; }
	w->L = lua_newstate(Allocate, w);
	if (!w->L) { G->release(data); Fail(w, "loading", "out of memory"); return; }
	lua_atpanic(w->L, Panic);
	lua_pushcfunction(w->L, Prepare);
	if (!Call(w, 0, 0)) { G->release(data); Fail(w, "loading", lua_tostring(w->L, -1)); return; }
	lua_settop(w->L, 0);
	bad = LoadText(w->L, data, size, w->file);
	G->release(data);
	if (bad || !Call(w, 0, 0)) { Fail(w, "loading", lua_tostring(w->L, -1)); return; }
	if (!w->self) { Fail(w, "loading", "the file never called TA.Widget"); return; }
	lua_settop(w->L, 0);
	lua_rawgeti(w->L, LUA_REGISTRYINDEX, w->self);
	for (i = 0; i < F_COUNT; i++)
	{
		RawField(w->L, 1, FUNCTIONS[i]);
		if (lua_isfunction(w->L, -1)) w->has |= 1 << i;
		lua_pop(w->L, 1);
	}
	w->state = w->on ? WG_WAITING : WG_OFF;
}

static void WG Found(void *unused, const char *path)
{
	Widget *w;
	int i;
	(void)unused;
	if (s_count == MAX_WIDGETS || strlen(path) >= MAX_PATH) return;
	for (i = 0; i < s_count; i++)
		if (!_stricmp(s_widgets[i]->file, path)) return;
	w = (Widget *)calloc(1, sizeof *w);
	if (!w) return;
	Copy(w->file, sizeof w->file, path);
	s_widgets[s_count++] = w;
}

static int ByLayer(const void *a, const void *b)
{
	const Widget *x = *(Widget *const *)a, *y = *(Widget *const *)b;
	return x->layer != y->layer ? (x->layer < y->layer ? -1 : 1) : _stricmp(x->file, y->file);
}

/* What a file holds, for the player's list: a line for each. */
static void LoadAll(void)
{
	int i;
	G->list(Found, NULL);
	for (i = 0; i < s_count; i++) LoadWidget(s_widgets[i]);
	qsort(s_widgets, s_count, sizeof s_widgets[0], ByLayer);
	for (i = 0; i < s_count; i++)
		if (s_widgets[i]->state != WG_FAILED)
			Log("[Widgets] %s: \"%s\", %s", s_widgets[i]->file, s_widgets[i]->name, s_widgets[i]->on ? "on" : "off");
}

int WG WgHostStart(const WgGame *game)
{
	G = game;
	if (!s_watchThread)
	{
		InitializeCriticalSection(&s_watchLock);
		s_watchWake = CreateEventA(NULL, FALSE, FALSE, NULL);
		s_watchThread = (HANDLE)_beginthreadex(NULL, 0, Watch, NULL, 0, NULL);
		Log("[Widgets] %s, widgets are Lua 5.1", LUAJIT_VERSION);
	}
	WgHostStop();
	LoadAll();
	return s_count;
}

static void StopWidget(Widget *w)
{
	if (w->state == WG_RUNNING && Push(w, F_STOP)) Run(w, F_STOP, 0, 0);
}

static void FreeWidget(Widget *w)
{
	int i;
	StopWidget(w);
	Close(w);
	WgScaledFree(w->scaledMap);
	WgScaledFree(w->scaledMega);
	for (i = 0; i < 64; i++) WgScaledFree(w->scaledButtons[i]);
	free(w->commands);
	free(w->strings);
	free(w);
}

void WG WgHostStop(void)
{
	int i;
	if (s_running) return;
	for (i = 0; i < s_count; i++) FreeWidget(s_widgets[i]);
	s_count = 0;
	s_parts = 0;
	s_capture = NULL;
}

void WG WgHostReload(void)
{
	if (s_running || !G) return;
	WgHostStop();
	LoadAll();
}

/* ---------------------------------------------------------------------------------- frames */

static void Begin(Widget *w)
{   /* from waiting to running: files, Start */
	if (!w->filesLoaded)
	{
		lua_settop(w->L, 0);
		lua_pushcfunction(w->L, LoadFiles);
		if (!Call(w, 0, 0)) { Fail(w, "loading its files", lua_tostring(w->L, -1)); return; }
		w->filesLoaded = 1;
	}
	if (Push(w, F_START) && !Run(w, F_START, 0, 0)) return;
	w->state = WG_RUNNING;
	w->ready = 0;
	w->redraw = 1;
	w->sizeW = w->sizeH = 0;
}

static void DrawList(Widget *w, const WgSurface *s)
{
	int i;
	for (i = 0; i < w->commandCount; i++)
	{
		const Command *c = &w->commands[i];
		switch (c->kind)
		{
		case C_BOX: WgBox(s, c->x, c->y, c->w, c->h, c->color); break;
		case C_FRAME: WgFrame(s, c->x, c->y, c->w, c->h, c->n, c->color); break;
		case C_LINE:
		{   /* as thick as a border of one */
			const int steep = abs(c->h - c->y) > abs(c->w - c->x), thick = max(1, Px(1));
			int j;
			for (j = 0; j < thick; j++)
			{
				const int dx = steep ? j - thick / 2 : 0, dy = steep ? 0 : j - thick / 2;
				WgLine(s, c->x + dx, c->y + dy, c->w + dx, c->h + dy, c->color);
			}
			break;
		}
		case C_CIRCLE: WgCircle(s, c->x, c->y, c->w, c->n, c->color); break;
		case C_TEXT:
		{
			WgTextStyle t;
			t.face = c->face < 0 ? NULL : w->strings + c->face;
			t.size = c->size;
			t.bold = c->bold;
			t.align = c->align;
			t.shadow = c->shadow;
			t.how = c->how;
			t.color = c->color;
			WgText(s, w->strings + c->text, c->x, c->y, &t);
			break;
		}
		case C_IMAGE:
			if (c->n <= w->imageCount) WgDrawImage(s, WgImageFrame(w->images[c->n - 1], c->frame), c->part[2] ? c->part : NULL, c->x, c->y, c->w, c->h, c->m, c->how);
			break;
		case C_PANEL:
			if (c->n <= w->imageCount) WgDrawPanel(s, WgImageFrame(w->images[c->n - 1], c->frame), c->part[2] ? c->part : NULL, c->x, c->y, c->w, c->h, c->border, c->scale, c->tile, c->m, c->how);
			break;
		case C_MINIMAP:
		{
			WgPixels p;
			if (!w->scaledMap) w->scaledMap = WgScaledNew();
			if (G->minimapPixels(&p)) WgDrawPixelsSmooth(s, w->scaledMap, p.bits, p.pitch, p.w, p.h, c->x, c->y, c->w, c->h, c->how);
			break;
		}
		case C_MEGAMAP:
		{
			WgPixels p;
			if (!w->scaledMega) w->scaledMega = WgScaledNew();
			if (G->megamapPixels(w->megaW, w->megaH, &p)) WgDrawPixelsSmooth(s, w->scaledMega, p.bits, p.pitch, p.w, p.h, c->x, c->y, c->w, c->h, c->how);
			break;
		}
		case C_BUTTON:
		{
			WgPixels p;
			WgScaled **kept = &w->scaledButtons[c->n & 63];
			if (!*kept) *kept = WgScaledNew();
			if (G->buttonPixels(c->n, w->strings + c->text, &p)) WgDrawPixelsSmooth(s, *kept, p.bits, p.pitch, p.w, p.h, c->x, c->y, c->w, c->h, c->how);
			break;
		}
		case C_CAMERA:
		{
			double l, t, r, b;
			if (G->cameraBox(&l, &t, &r, &b))
			{
				const int x = c->x + (int)(l * c->w), y = c->y + (int)(t * c->h);
				WgFrame(s, x, y, max(2, c->x + (int)(r * c->w) - x), max(2, c->y + (int)(b * c->h) - y), c->n, c->color);
			}
			break;
		}
		}
	}
}

void WG WgHostFrame(const WgSurface *s, int screenW, int screenH, double scale, double now, int allowed)
{
	const double dt = max(0, min(now - s_now, 1));
	int i, taken = 0, orders = 0;
	static double since;
	static int frames;

	s_now = now;
	s_screenW = screenW;
	s_screenH = screenH;
	s_scale = max(0.25, min(scale, 8));
	LookAtGafs();
	frames++;
	if (now - since >= 1) { s_frameRate = frames / (now - since); since = now; frames = 0; }
	/* the first by layer gets a part */
	for (i = 0; i < s_count; i++)
	{
		Widget *w = s_widgets[i];
		const double was = w->ms;
		double start;
		w->ms = 0;
		if (w->state != WG_WAITING && w->state != WG_RUNNING) continue;
		if (w->parts & (taken | ~allowed))
		{
			if (w->state == WG_RUNNING)
			{
				StopWidget(w);
				if (w->state == WG_FAILED) continue;
				w->state = WG_WAITING;
				w->ready = 0;
				w->commandCount = 0;
				if (s_capture == w) s_capture = NULL;
			}
			Copy(w->why, sizeof w->why, w->parts & taken ? "another widget has its place" : "its part of the HUD is set to the original or off");
			continue;
		}
		w->why[0] = 0;
		if (w->state == WG_WAITING) Begin(w);
		if (w->state != WG_RUNNING) continue;
		if (w->sizeW != screenW || w->sizeH != screenH || w->sizeScale != s_scale)
		{
			w->sizeW = screenW;
			w->sizeH = screenH;
			w->sizeScale = s_scale;
			w->redraw = 1;
			if (Push(w, F_RESIZE))
			{
				PushPlace(w->L, screenW);
				PushPlace(w->L, screenH);
				if (!Run(w, F_RESIZE, 2, 0)) continue;
			}
		}
		if (Push(w, F_UPDATE))
		{
			lua_pushnumber(w->L, dt);
			if (!Run(w, F_UPDATE, 1, 0)) continue;
		}
		if ((w->redraw || (w->refresh >= 0 && now - w->drawnAt >= w->refresh)) && Push(w, F_DRAW))
		{
			int ok;
			w->redraw = 0;
			w->drawnAt = now;
			w->commandCount = 0;
			w->stringSize = 0;
			w->keepsOrders = 0;
			s_drawing = 1;
			ok = Run(w, F_DRAW, 0, 0);
			s_drawing = 0;
			if (!ok) continue;                  /* the original is back with this very frame */
		}
		w->ready = 1;
		taken |= w->parts;
		orders |= w->keepsOrders;
		start = Milliseconds();
		DrawList(w, s);
		w->ms += Milliseconds() - start;
		w->ms = was + (w->ms - was) * 0.05;
	}
	s_parts = taken;
	G->keepOrders(orders);
}

void WG WgHostDrawAgain(const WgSurface *s)
{
	int i;
	LookAtGafs();
	for (i = 0; i < s_count; i++)
		if (s_widgets[i]->state == WG_RUNNING && s_widgets[i]->ready) DrawList(s_widgets[i], s);
}

int WG WgHostParts(void) { return s_parts; }

int WG WgHostAreas(WgArea *areas, int max)
{
	int i, j, n = 0;
	for (i = 0; i < s_count; i++)
	{
		const Widget *w = s_widgets[i];
		if (w->state != WG_RUNNING || !w->ready) continue;
		for (j = 0; j < w->commandCount && n < max; j++)
		{
			const Command *c = &w->commands[j];
			if (c->kind != C_AREA) continue;
			areas[n].kind = c->area == AREA_MENU ? WG_AREA_COVER : c->area;
			areas[n].x = c->x; areas[n].y = c->y; areas[n].w = c->w; areas[n].h = c->h;
			areas[n].button = c->n;
			Copy(areas[n].name, sizeof areas[n].name, c->text < 0 ? "" : w->strings + c->text);
			n++;
		}
	}
	return n;
}

/* ---------------------------------------------------------------------------------- input */

static int MouseTo(Widget *w, int f, int x, int y, int button)
{
	static const char *const names[] = { "left", "right", "middle" };
	int taken;
	if (!Push(w, f)) return 0;
	PushPlace(w->L, x);
	PushPlace(w->L, y);
	if (f == F_WHEEL) lua_pushinteger(w->L, button);
	else if (f != F_MOVE) lua_pushstring(w->L, names[button < 0 || button > 2 ? 0 : button]);
	if (!Run(w, f, f == F_MOVE ? 2 : 3, 1)) return 0;
	taken = lua_toboolean(w->L, -1);
	lua_settop(w->L, 0);
	return taken;
}

/* Never from inside Lua: what it calls in the game must find the game's processor settings. */
static void PressMenu(void)
{
	const int id = s_menuPress;
	s_menuPress = 0;
	if (id) G->pressMenu(id, s_menuRight);
}

int WG WgHostMouse(int what, int x, int y, int button)
{
	int i, taken = 0, may;
	if (s_running) return 0;
	if (s_menuHeld && what != WG_DOWN && what != WG_WHEEL)
	{
		if (what == WG_UP) s_menuHeld = 0;
		return 1;
	}
	s_menuHeld = 0;
	if (s_capture && what != WG_DOWN && what != WG_WHEEL)
	{
		Widget *w = s_capture;
		MouseTo(w, what == WG_UP ? F_UP : F_MOVE, x, y, button);
		if (what == WG_UP) s_capture = NULL;
		return 1;
	}
	if (what != WG_DOWN && what != WG_WHEEL) return 0;
	may = what == WG_DOWN;                      /* the one press, for whichever widget presses first */
	for (i = s_count - 1; i >= 0 && !taken; i--)
	{
		Widget *w = s_widgets[i];
		const Command *c;
		if (w->state != WG_RUNNING || !w->ready) continue;
		if (what == WG_DOWN && (c = AreaAt(w, x, y)) != NULL)
		{   /* an area given to the game's own control: the press is the game's */
			if (c->area != AREA_MENU) return 0;
			s_menuHeld = 1;
			if (button < 2) G->pressMenu(c->n, button);
			return 1;
		}
		s_mayPress = may;
		taken = MouseTo(w, what == WG_DOWN ? F_DOWN : F_WHEEL, x, y, button);
		may = s_mayPress;
		s_mayPress = 0;
		PressMenu();
		if (taken && what == WG_DOWN && w->state == WG_RUNNING) s_capture = w;
	}
	return taken;
}

int WG WgHostKey(int down, const char *key, int shift, int ctrl, int alt)
{
	int i, taken = 0, may = down;               /* the one press, for whichever widget presses first */
	if (s_running) return 0;
	for (i = s_count - 1; i >= 0 && !taken; i--)
	{
		Widget *w = s_widgets[i];
		const int f = down ? F_KEYDOWN : F_KEYUP;
		if (w->state != WG_RUNNING || !w->ready || !Push(w, f)) continue;
		lua_pushstring(w->L, key);
		lua_pushboolean(w->L, shift);
		lua_pushboolean(w->L, ctrl);
		lua_pushboolean(w->L, alt);
		s_mayPress = may;
		if (Run(w, f, 4, 1)) { taken = lua_toboolean(w->L, -1); lua_settop(w->L, 0); }
		may = s_mayPress;
		s_mayPress = 0;
		PressMenu();
	}
	return taken;
}

/* ---------------------------------------------------------------------------------- the player's list */

int WG WgHostCount(void) { return s_count; }

int WG WgHostInfo(int i, WgInfo *info)
{
	const Widget *w;
	if (i < 0 || i >= s_count) return 0;
	w = s_widgets[i];
	info->file = w->file;
	info->name = w->name;
	info->description = w->description;
	info->author = w->author;
	info->why = w->why;
	info->state = w->state;
	info->on = w->on > 0;
	info->parts = w->parts;
	info->runs = w->state == WG_RUNNING;
	info->milliseconds = w->ms;
	info->memory = w->memory + w->imageMemory;
	return 1;
}

void WG WgHostSwitch(int i, int on)
{
	Widget *w;
	if (i < 0 || i >= s_count || s_running) return;
	w = s_widgets[i];
	G->save(w->file, "enabled", on ? "1" : "0");
	StopWidget(w);
	/* a fresh start: the file is read again, and a failure forgotten */
	LoadWidget(w);
}

#endif
