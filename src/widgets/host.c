/* In the DLL only with LUA_WIDGETS_ENABLE; host_test.py builds it alone, with WG_STANDALONE. */
#ifndef WG_STANDALONE
#include "../DDraw/config.h"
#endif
#if defined(WG_STANDALONE) || LUA_WIDGETS_ENABLE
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
#include "luajit.h"
#include "host.h"
#include "../lua/core.h"

#define MAX_WIDGETS 64
#define MAX_COMMANDS 4096
#define MAX_IMAGES 512
#define MEMORY_LIMIT (64u << 20)                /* a widget's Lua memory, and its pictures' */

/* What a script holds of the game: a unit and a player by their numbers, a weapon by its unit's and
   its slot, a picture. An image's id: of the widget's own from 1, or one of these. */
enum { IMAGE_MINIMAP = -1, IMAGE_MEGAMAP = -2, IMAGE_BUTTON = -3 };
typedef struct Image { int id, frame, button; char name[20]; } Image;   /* button, name: whose picture it is */
typedef struct Held { int id, slot; } Held;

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
	LcGuard guard;                              /* core.h: its Lua memory, time, depth and lines */
	size_t imageMemory;
	Command *commands;
	int commandCount, commandRoom;
	char *strings;
	int stringSize, stringRoom;
	WgImage *images[MAX_IMAGES];
	char *imageNames[MAX_IMAGES];
	struct GafFile *gafs[MAX_IMAGES];           /* the file of each, if it is a sprite */
	int imageCount;
	char noPicture[1024];                       /* "|NAME|..." of the types whose info.image found nothing, */
	double noPictureAt;                         /* since then: another unit selected may have them */
	WgScaled *scaledMap, *scaledMega, *scaledButtons[64];
	int megaW, megaH;                           /* the room Game.MapImage was last asked for, in screen pixels */
	struct { char name[32], face[64]; int rows; } fonts[8];     /* rows: the height of one of TA's own */
	int fontCount;
	double ms;
} Widget;

enum { F_ACTIVATE, F_DEACTIVATE, F_RESIZED, F_UPDATE, F_DRAW, F_DOWN, F_UP, F_MOVE, F_WHEEL, F_KEYDOWN, F_KEYUP, F_COUNT };
static const char *const FUNCTIONS[F_COUNT] = { "Activate", "Deactivate", "Resized", "Update", "Draw", "MouseDown", "MouseUp",
	"MouseMove", "MouseWheel", "KeyDown", "KeyUp" };

static const WgGame *G;
static Widget *s_widgets[MAX_WIDGETS];          /* by layer: the first is drawn first */
static int s_count, s_parts, s_screenW, s_screenH;
static double s_now, s_frameRate;
static double s_scale = 1;                      /* screen pixels to one of a widget's */
static Widget *s_capture;                       /* got the MouseDown, so gets what follows */
static int s_mayPress;                          /* one press of a game button for one real press */
static int s_mayMenu;                           /* one press of the unit's menu, likewise */
static int s_menuPress, s_menuRight;            /* a press on the build menu, for after the call into Lua */
static int s_menuHeld;                          /* the mouse button that made one is still down */
static int s_drawing, s_running;                /* depth of calls into Lua */
static GafFile *s_gafs;
static unsigned s_call;                         /* the call into Lua in progress: the game stands still in one */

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

/* A widget's guards are the core's (core.h), one LcGuard a widget. Its time is the clock's alone:
   what a widget does changes nothing in the game, so no count of instructions is kept. */
static const char *s_stack;                     /* the processor's stack where the outermost call into Lua began */
static int s_started;

/* Only for an error outside every protected call, after which Lua ends the process. */
static int Panic(lua_State *L)
{
	Log("[Widgets] Lua gave up: %s", lua_tostring(L, -1));
	return 0;
}

/* Calls the function under its nargs arguments. 0 and the error on the stack if it failed. */
static int Call(Widget *w, int nargs, int nresults)
{
	lua_State *L = w->L;
	LcGuard *const g = &w->guard;
	const int base = lua_gettop(L) - nargs;
	const double start = Milliseconds();
	LcFpu fpu;
	int failed;

	lua_pushcfunction(L, LcTraceback);
	lua_insert(L, base);
	LcFpuEnter(&fpu);
	if (!s_running) { s_stack = (const char *)&fpu; s_call++; }
	s_running++;
	LcEnter(g, s_stack);
	LcArm(L, 0);
	failed = lua_pcall(L, nargs, nresults, base);
	LcLeave(g);
	s_running--;
	if (g->calls) LcArm(L, 0);                  /* the call this one was made from goes on */
	else LcDisarm(L);
	LcFpuLeave(&fpu);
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
		LcFpu fpu;
		LcFpuEnter(&fpu);
		lua_close(w->L);
		LcFpuLeave(&fpu);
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

/* ---------------------------------------------------------------------------------- a widget's own functions */

static Widget *Self(lua_State *L)
{
	return (Widget *)((char *)LcGuardOf(L) - offsetof(Widget, guard));
}

/* The widget a function of self is called on: the one whose script this is. */
static Widget *Own(lua_State *L)
{
	Widget *w = Self(L);
	int is = lua_istable(L, 1);
	lua_rawgeti(L, LUA_REGISTRYINDEX, w->self);
	is = is && lua_rawequal(L, 1, -1);
	lua_pop(L, 1);
	if (!is) luaL_error(L, "call it on the widget, with a colon: self:DrawBox(...)");
	return w;
}

/* Whether the value at i is one of the kind the host made: "unit", "player", "image" and so on. */
static int IsA(lua_State *L, int i, const char *kind)
{
	int is;
	if (lua_type(L, i) != LUA_TUSERDATA || !lua_getmetatable(L, i)) return 0;
	lua_getfield(L, LUA_REGISTRYINDEX, kind);
	is = lua_rawequal(L, -1, -2);
	lua_pop(L, 2);
	return is;
}
static void BeA(lua_State *L, const char *kind)
{
	lua_getfield(L, LUA_REGISTRYINDEX, kind);
	lua_setmetatable(L, -2);
}
static void PushHeld(lua_State *L, const char *kind, int id, int slot)
{
	Held *h = (Held *)lua_newuserdata(L, sizeof *h);
	h->id = id;
	h->slot = slot;
	BeA(L, kind);
}
static int IdOf(lua_State *L, int i) { return ((const Held *)lua_touserdata(L, i))->id; }

static int PushImage(lua_State *L, int id, int frame, int button, const char *name)
{
	Image *m = (Image *)lua_newuserdata(L, sizeof *m);
	memset(m, 0, sizeof *m);
	m->id = id;
	m->frame = frame;
	m->button = button;
	Copy(m->name, sizeof m->name, name);
	BeA(L, "image");
	return 1;
}
static const Image *ImageAt(lua_State *L, int i)
{
	if (!IsA(L, i, "image")) luaL_argerror(L, i, "not an image");
	return (const Image *)lua_touserdata(L, i);
}
/* One of the widget's own pictures or a unit's, not the map's or a button's. */
static const Image *PictureAt(lua_State *L, int i)
{
	const Image *m = ImageAt(L, i);
	if (m->id < 1 || m->id > Self(L)->imageCount) luaL_argerror(L, i, "not an image of the widget's own");
	return m;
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

/* 0xRRGGBB, or Game.Color's answer, which holds how see-through it is above those 24 bits */
static WgColor ToColor(lua_State *L, int i, double v)
{
	const WgColor c = v >= 0 && v < 4294967296.0 ? (WgColor)v : 0;
	if (v < 0 || v >= 4294967296.0) luaL_argerror(L, i, "not a colour");
	return c >> 24 ? c : c | 0xFF000000u;
}

static Command *Add(lua_State *L, int kind)
{
	Widget *w = Own(L);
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
	Place(&c, Int(L, 2), Int(L, 3), Int(L, 4), Int(L, 5));
	c.color = ToColor(L, 6, luaL_checknumber(L, 6));
	if (!lua_isnoneornil(L, 7)) { c.kind = C_FRAME; c.n = max(1, Px(min(Int(L, 7), 100))); }
	Self(L)->commands[Self(L)->commandCount++] = c;
	return 0;
}

static int T_DrawLine(lua_State *L)
{
	Command c = *Add(L, C_LINE);
	c.x = Px(Int(L, 2)); c.y = Px(Int(L, 3)); c.w = Px(Int(L, 4)); c.h = Px(Int(L, 5));
	c.color = ToColor(L, 6, luaL_checknumber(L, 6));
	Self(L)->commands[Self(L)->commandCount++] = c;
	return 0;
}

static int T_DrawCircle(lua_State *L)
{
	Command c = *Add(L, C_CIRCLE);
	const int r = Int(L, 4);
	c.x = Px(Int(L, 2)); c.y = Px(Int(L, 3));
	if (r < 0) return luaL_argerror(L, 4, "less than nothing");
	c.w = Px(lua_tonumber(L, 4));
	c.color = ToColor(L, 5, luaL_checknumber(L, 5));
	if (!lua_isnoneornil(L, 6)) c.n = max(1, Px(min(Int(L, 6), 100)));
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
	const char *text;
	Add(L, C_TEXT);
	text = luaL_checkstring(L, 2);
	Style(L, 5, &s);
	c = *Add(L, C_TEXT);
	c.x = Px(Int(L, 3)); c.y = Px(Int(L, 4));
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
	if (!id || !n) return luaL_argerror(L, i, "not a button from Game.PanelButtons() or Game.BuildButtons()");
	Copy(name, 20, n);
	lua_pop(L, 2);
	return id;
}

/* The frame and the part of a picture that the table at i asks for; i 0: no table. c->frame: the one
   without it. w, h: its size. */
static WgImage *Choose(lua_State *L, WgImage *image, int i, Command *c, int *w, int *h)
{
	const int table = i && !lua_isnoneornil(L, i);
	int k;
	if (table)
	{
		luaL_checktype(L, i, LUA_TTABLE);
		lua_getfield(L, i, "frame");
		if (!lua_isnil(L, -1)) c->frame = (int)luaL_checkinteger(L, -1) - 1;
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

/* self:DrawImage(image, x, y [, w, h [, opacity or { opacity, frame, part, enlarge, shrink }]]) */
static int T_DrawImage(lua_State *L)
{
	Widget *w = Self(L);
	Command c = *Add(L, C_IMAGE);
	const Image *m = ImageAt(L, 2);
	const int image = m->id, options = lua_istable(L, 7);
	double opacity = 1;
	c.n = image;
	c.frame = m->frame;
	if (options)
	{
		lua_getfield(L, 7, "opacity");
		if (!lua_isnil(L, -1)) opacity = luaL_checknumber(L, -1);
		lua_pop(L, 1);
		c.how = Resizing(L, 7);
	}
	else opacity = luaL_optnumber(L, 7, 1);
	c.m = (int)(max(0, min(opacity, 1)) * 255);
	if (image > 0 && image <= w->imageCount)
	{
		Choose(L, w->images[image - 1], options ? 7 : 0, &c, &c.w, &c.h);
		if (!lua_isnoneornil(L, 5)) { c.w = Int(L, 5); c.h = Int(L, 6); }
	}
	else
	{
		WgPixels p;
		if (image == IMAGE_MEGAMAP && lua_isnoneornil(L, 5) && G->megamapPixels(w->megaW, w->megaH, &p))
		{   /* at its own size */
			c.w = (int)(p.w / s_scale + 0.5);
			c.h = (int)(p.h / s_scale + 0.5);
		}
		else { c.w = Int(L, 5); c.h = Int(L, 6); }
		if (image == IMAGE_MINIMAP) c.kind = C_MINIMAP;
		else if (image == IMAGE_MEGAMAP) c.kind = C_MEGAMAP;
		else if (image == IMAGE_BUTTON)
		{
			c.kind = C_BUTTON;
			c.n = m->button;
			c.text = Keep(L, m->name);
		}
		else return luaL_argerror(L, 2, "not an image");
	}
	Place(&c, Int(L, 3), Int(L, 4), c.w, c.h);
	w->commands[w->commandCount++] = c;
	return 0;
}

/* self:DrawAnimation(image, x, y [, { time, loop, scale, opacity, enlarge, shrink }]): the frame for that time, its point
   on x, y. False when it is over. */
static int T_DrawAnimation(lua_State *L)
{
	Widget *w = Self(L);
	Command c = *Add(L, C_IMAGE);
	const int image = PictureAt(L, 2)->id;
	double time = s_now, scale = 1, opacity = 1;
	int loop = 1, iw, ih, px, py;
	if (!lua_isnoneornil(L, 5))
	{
		luaL_checktype(L, 5, LUA_TTABLE);
		lua_getfield(L, 5, "time");
		if (!lua_isnil(L, -1)) time = luaL_checknumber(L, -1);
		if (!(time > -1e9 && time < 1e9)) return luaL_argerror(L, 5, "time is in seconds");
		lua_getfield(L, 5, "loop");
		loop = lua_isnil(L, -1) || lua_toboolean(L, -1);
		lua_getfield(L, 5, "scale");
		if (!lua_isnil(L, -1)) scale = luaL_checknumber(L, -1);
		if (!(scale >= 0.01 && scale <= 100)) return luaL_argerror(L, 5, "scale is from 0.01 to 100");
		lua_getfield(L, 5, "opacity");
		if (!lua_isnil(L, -1)) opacity = luaL_checknumber(L, -1);
		c.how = Resizing(L, 5);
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
		c.x = Px(Int(L, 3)) - (int)floor(px * scale + 0.5);
		c.y = Px(Int(L, 4)) - (int)floor(py * scale + 0.5);
		c.w = max(1, (int)(iw * scale + 0.5));
		c.h = max(1, (int)(ih * scale + 0.5));
		w->commands[w->commandCount++] = c;
	}
	lua_pushboolean(L, c.frame >= 0);
	return 1;
}

/* self:DrawPanel(image, x, y, w, h [, { border = 12 or { left, top, right, bottom }, tile, scale, opacity, frame, part, enlarge, shrink }]) */
static int T_DrawPanel(lua_State *L)
{
	Widget *w = Self(L);
	Command c = *Add(L, C_PANEL);
	const Image *m = PictureAt(L, 2);
	const int image = m->id;
	double opacity = 1;
	int i, iw, ih;
	c.n = image;
	c.frame = m->frame;
	c.scale = 1;
	Choose(L, w->images[image - 1], 7, &c, &iw, &ih);
	for (i = 0; i < 4; i++) c.border[i] = (short)((i & 1 ? ih : iw) / 3);
	if (!lua_isnoneornil(L, 7))
	{
		luaL_checktype(L, 7, LUA_TTABLE);
		lua_getfield(L, 7, "border");
		if (!lua_isnil(L, -1))
			for (i = 0; i < 4; i++)
			{
				const int table = lua_istable(L, -1);
				double b;
				if (table) lua_rawgeti(L, -1, i + 1);
				if (!lua_isnumber(L, -1)) return luaL_argerror(L, 7, "border is a number, or four: left, top, right, bottom");
				b = lua_tonumber(L, -1);
				if (!(b >= 0 && b <= 4096)) return luaL_argerror(L, 7, "border is from 0 to the size of the picture");
				c.border[i] = (short)b;
				if (table) lua_pop(L, 1);
			}
		lua_getfield(L, 7, "scale");
		if (!lua_isnil(L, -1)) c.scale = luaL_checknumber(L, -1);
		if (!(c.scale >= 0.01 && c.scale <= 100)) return luaL_argerror(L, 7, "scale is from 0.01 to 100");
		lua_getfield(L, 7, "opacity");
		if (!lua_isnil(L, -1)) opacity = luaL_checknumber(L, -1);
		lua_getfield(L, 7, "tile");
		c.tile = lua_toboolean(L, -1);
		c.how = Resizing(L, 7);
	}
	if (c.border[0] + c.border[2] >= iw || c.border[1] + c.border[3] >= ih)
		return luaL_error(L, "the borders leave nothing of the picture, which is %d x %d", iw, ih);
	c.scale *= s_scale;
	c.m = (int)(max(0, min(opacity, 1)) * 255);
	Place(&c, Int(L, 3), Int(L, 4), Int(L, 5), Int(L, 6));
	w->commands[w->commandCount++] = c;
	return 0;
}

static int T_DrawCameraBox(lua_State *L)
{
	Command c = *Add(L, C_CAMERA);
	Place(&c, Int(L, 2), Int(L, 3), Int(L, 4), Int(L, 5));
	c.n = max(1, Px(1));
	c.color = ToColor(L, 6, luaL_optnumber(L, 6, 0xFFFFFF));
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
static int T_Cover(lua_State *L) { return AddArea(L, WG_AREA_COVER, 2, 0, NULL); }
static int T_PlaceMinimap(lua_State *L) { return AddArea(L, WG_AREA_MINIMAP, 2, 0, NULL); }
static int T_PlaceButton(lua_State *L)
{
	char name[20];
	int id;
	Own(L);
	id = ButtonId(L, 2, name);
	return AddArea(L, id >= WG_MENU_ID ? AREA_MENU : WG_AREA_BUTTON, 3, id, name);
}

/* ---------------------------------------------------------------------------------- images */

/* image.w, image.h in its own pixels, image.frames, and image.x, image.y: the point of it TA puts
   where it draws. */
static int ImageIndex(lua_State *L)
{
	const Widget *w = Self(L);
	const Image *m = (const Image *)lua_touserdata(L, 1);
	const char *key = lua_type(L, 2) == LUA_TSTRING ? lua_tostring(L, 2) : "";
	const int wide = !strcmp(key, "w"), high = !strcmp(key, "h"), px = !strcmp(key, "x"), py = !strcmp(key, "y");
	int a, b;
	lua_pushvalue(L, 2);
	lua_rawget(L, lua_upvalueindex(1));
	if (!lua_isnil(L, -1)) return 1;
	if (!strcmp(key, "frames")) { lua_pushinteger(L, m->id > 0 && m->id <= w->imageCount ? WgImageFrames(w->images[m->id - 1]) : 1); return 1; }
	if (!wide && !high && !px && !py) return 0;
	if (m->id > 0 && m->id <= w->imageCount)
	{
		WgImage *image = WgImageFrame(w->images[m->id - 1], m->frame);
		if (px || py) WgImagePoint(image, &a, &b);
		else WgImageSize(image, &a, &b);
	}
	else
	{
		WgPixels p;
		if (px || py) return 0;
		if (m->id == IMAGE_MEGAMAP)
		{
			if (!G->megamapPixels(w->megaW, w->megaH, &p)) return 0;
			PushPlace(L, wide ? p.w : p.h);
			return 1;
		}
		if (!(m->id == IMAGE_MINIMAP ? G->minimapPixels(&p) : G->buttonPixels(m->button, m->name, &p))) return 0;
		a = p.w;
		b = p.h;
	}
	lua_pushinteger(L, wide || px ? a : b);
	return 1;
}

/* image:Frame(n) --> the image of one frame of a sprite, from 1 */
static int I_Frame(lua_State *L)
{
	const Image *m = PictureAt(L, 1);
	const int n = (int)luaL_checkinteger(L, 2), frames = WgImageFrames(Self(L)->images[m->id - 1]);
	if (n < 1 || n > frames) return luaL_error(L, "frame %d of a picture with %d", n, frames);
	return PushImage(L, m->id, n - 1, 0, "");
}

/* Game.MapImage() --> TA's minimap; Game.MapImage(w, h) --> the megamap's picture, made for that room
   on the screen. Nothing while there is none. */
static int T_MapImage(lua_State *L)
{
	Widget *w = Self(L);
	WgPixels p;
	int pw, ph;
	if (lua_isnoneornil(L, 1)) return G->minimapPixels(&p) ? PushImage(L, IMAGE_MINIMAP, 0, 0, "") : 0;
	pw = (int)(luaL_checknumber(L, 1) * s_scale + 0.5);
	ph = (int)(luaL_checknumber(L, 2) * s_scale + 0.5);
	if (!G->megamapPixels(pw, ph, &p)) return 0;
	w->megaW = pw;
	w->megaH = ph;
	return PushImage(L, IMAGE_MEGAMAP, 0, 0, "");
}
static WgButton s_buttons[256];

/* button.image: as TA has drawn it, text and state included. The button is at 1. */
static int ButtonImage(lua_State *L)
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
	return PushImage(L, IMAGE_BUTTON, 0, id, name);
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

/* info.image: a unit's build picture. The info is at 1. */
static int InfoIndex(lua_State *L)
{
	Widget *w = Self(L);
	char name[40], missing[40], path[MAX_PATH];
	int id;
	WgImage *image;
	if (lua_type(L, 2) != LUA_TSTRING || strcmp(lua_tostring(L, 2), "image")) return 0;
	lua_pushliteral(L, "name");
	lua_rawget(L, 1);
	if (lua_type(L, -1) != LUA_TSTRING) return 0;
	_snprintf(name, sizeof name, "*%.31s", lua_tostring(L, -1));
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
	return id ? PushImage(L, id, 0, 0, "") : 0;
}

/* ---------------------------------------------------------------------------------- the Game table */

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

/* Game.Part(name) --> { x, y, w, h }: TA's own part, or all that the widget in its place covered when
   it last drew; with `original`, the same of TA's own while that one shows */
static int PartsOf(lua_State *L, const char *name);
static void PushArea(lua_State *L, double x, double y, double w, double h)
{
	lua_createtable(L, 0, 5);
	PushPlace(L, x); lua_setfield(L, -2, "x");
	PushPlace(L, y); lua_setfield(L, -2, "y");
	PushPlace(L, w); lua_setfield(L, -2, "w");
	PushPlace(L, h); lua_setfield(L, -2, "h");
}
static int T_Part(lua_State *L)
{
	const int part = PartsOf(L, luaL_checkstring(L, 1));
	int i, j, left = INT_MAX, top = INT_MAX, right = INT_MIN, bottom = INT_MIN;
	WgRect own;
	const int shown = G->originalArea(part, &own);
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
	if (right > left) PushArea(L, left, top, right - left, bottom - top);
	else if (shown) PushArea(L, own.x, own.y, own.w, own.h);
	else return 0;
	if (shown)
	{
		PushArea(L, own.x, own.y, own.w, own.h);
		lua_setfield(L, -2, "original");
	}
	return 1;
}
static int T_Redraw(lua_State *L) { Own(L)->redraw = 1; return 0; }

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

/* ---- players: a script holds one by its number, and its fields are read when they are asked for */

static LcPlayer s_players[LC_MAX_PLAYERS];
static int Players(void)                        /* asked for once in a call into Lua */
{
	static unsigned asked;
	static int count;
	if (asked != s_call)
	{
		memset(s_players, 0, sizeof s_players);
		count = G->players(s_players, LC_MAX_PLAYERS);
		asked = s_call;
	}
	return count;
}
static const LcPlayer *PlayerOf(int id)
{
	const int n = Players();
	int i;
	for (i = 0; i < n; i++) if (s_players[i].id == id) return &s_players[i];
	return NULL;
}
static void PushPlayer(lua_State *L, int id) { PushHeld(L, "player", id, 0); }

static int T_Players(lua_State *L)
{
	const int n = Players();
	int i, at = 0;
	lua_createtable(L, n, 0);
	for (i = 0; i < n; i++)
		if (!s_players[i].notInGame) { PushPlayer(L, s_players[i].id); lua_rawseti(L, -2, ++at); }
	return 1;
}
static int T_Player(lua_State *L)
{
	const double id = luaL_checknumber(L, 1);
	if (!(id >= 1 && id <= LC_MAX_PLAYERS && id == floor(id)) || !PlayerOf((int)id)) return 0;
	PushPlayer(L, (int)id);
	return 1;
}
static int Me(void)
{
	const int n = Players();
	int i;
	for (i = 0; i < n; i++) if (s_players[i].relation == LC_ME) return s_players[i].id;
	return 0;
}

static int PushValue(lua_State *L, const WgUnitValue *v)
{
	if (v->is == WG_VALUE_NUMBER) lua_pushnumber(L, v->number);
	else if (v->is == WG_VALUE_TEXT) lua_pushstring(L, v->text);
	else lua_pushboolean(L, v->is == WG_VALUE_TRUE);
	return 1;
}

/* player.shared.NAME: the value the player's units have under the name (self:SetShared) */
static int SharedIndex(lua_State *L)
{
	WgUnitValue v;
	size_t n;
	const char *name = lua_type(L, 2) == LUA_TSTRING ? lua_tolstring(L, 2, &n) : NULL;
	if (!name || !n || n >= sizeof v.name || memchr(name, 0, n)) return 0;
	memset(&v, 0, sizeof v);
	return IdOf(L, 1) == Me() && G->shared(name, &v) ? PushValue(L, &v) : 0;
}

static int PlayerIndex(lua_State *L)
{
	const int id = IdOf(L, 1);
	const char *key = lua_type(L, 2) == LUA_TSTRING ? lua_tostring(L, 2) : "";
	const LcPlayer *p;
	if (!strcmp(key, "id")) { lua_pushinteger(L, id); return 1; }
	if (!strcmp(key, "shared"))
	{   /* what a player's own units share, and no other's */
		if (id != Me()) return 0;
		PushHeld(L, "shared", id, 0);
		return 1;
	}
	p = PlayerOf(id);
	return p ? LcPlayerField(L, p, key) : 0;
}
static int PlayerText(lua_State *L) { lua_pushfstring(L, "player %d", IdOf(L, 1)); return 1; }

/* ---- units, the same way */

static const LcUnit *Seen(int id)               /* NULL: gone, or out of the player's sight */
{
	static LcUnit unit;
	static unsigned asked;
	static int of, seen;
	if (asked != s_call || of != id)
	{
		memset(&unit, 0, sizeof unit);
		seen = id > 0 && G->unit(id, &unit);
		of = id;
		asked = s_call;
	}
	return seen ? &unit : NULL;
}
static void PushUnit(lua_State *L, int id) { PushHeld(L, "unit", id, 0); }

/* The facts of a unit type, one table a type in a widget; 0 and nothing for a name the game has not. */
static void ShowInfo(lua_State *L) { BeA(L, "info"); }      /* info.image */
static int PushInfoOf(lua_State *L, const char *name)
{
	LcUnitInfo t;
	char upper[32];
	if (!*name || strlen(name) >= sizeof upper) return 0;
	Copy(upper, sizeof upper, name);
	CharUpperA(upper);
	lua_getfield(L, LUA_REGISTRYINDEX, "infos");
	lua_getfield(L, -1, upper);
	if (lua_istable(L, -1)) return 1;
	memset(&t, 0, sizeof t);
	if (!G->facts.unitInfo(upper, &t)) return 0;
	LcPushUnitInfo(L, &G->facts, &t);
	ShowInfo(L);
	lua_pushvalue(L, -1);
	lua_setfield(L, -4, upper);
	return 1;
}
static int T_UnitInfo(lua_State *L)
{
	int i, list;
	if (lua_type(L, 1) == LUA_TSTRING && lua_isnoneornil(L, 2)) return PushInfoOf(L, lua_tostring(L, 1));     /* the table unit.info is */
	list = lua_istable(L, 1);
	if (!LcUnitInfoCall(L, &G->facts)) return 0;
	if (!list) { ShowInfo(L); return 1; }
	for (i = 1; i <= (int)lua_objlen(L, -1); i++)
	{
		lua_rawgeti(L, -1, i);
		ShowInfo(L);
		lua_pop(L, 1);
	}
	return 1;
}
static int PushWeaponInfo(lua_State *L, const char *name)
{
	LcWeaponInfo w;
	memset(&w, 0, sizeof w);
	if (!G->facts.weaponInfo || !G->facts.weaponInfo(name, &w)) return 0;
	LcPushWeaponInfo(L, &w);
	return 1;
}
static int T_WeaponInfo(lua_State *L) { return PushWeaponInfo(L, luaL_checkstring(L, 1)); }

/* What a unit has besides facts.h's fields. From FIELD_ON on COB's numbers for them, of the player's
   own units, as all that follows. */
enum { FIELD_INFO, FIELD_OWNER, FIELD_X, FIELD_Y, FIELD_Z, FIELD_VX, FIELD_VY, FIELD_VZ, FIELD_HEADING, FIELD_LAYER, FIELD_HOST,
	FIELD_ROLE, FIELD_HARDPOINT, FIELD_ON, FIELD_ARMORED, FIELD_BUSY, FIELD_BUILDSTANCE, FIELD_YARDOPEN, FIELD_BUGGEROFF, FIELD_FIRESTATE,
	FIELD_MOVESTATE, FIELD_ORDER, FIELD_WEAPONS, FIELD_QUEUE, FIELD_MENU, FIELD_LONGESTRELOAD, FIELD_COUNT };
static const char *const UNIT_FIELDS[FIELD_COUNT] = { "info", "owner", "x", "y", "z", "vx", "vy", "vz", "heading", "layer", "host",
	"role", "hardpoint", "on", "armored", "busy", "buildStance", "yardOpen", "buggerOff", "fireState",
	"moveState", "order", "weapons", "queue", "menu", "longestReload" };

static double LongestReload(int id)
{
	double most = 0;
	int slot;
	for (slot = 1; slot <= WG_WEAPONS && G->facts.weaponInfo; slot++)
	{
		char name[32] = "";
		LcWeaponInfo w;
		memset(&w, 0, sizeof w);
		if (G->weaponName(id, slot, name) && G->facts.weaponInfo(name, &w) && w.reload > most) most = w.reload;
	}
	return most;
}

static int PushUnitField(lua_State *L, int id, const LcUnit *u, int f)
{
	static const char *const LAYERS[] = { "ground", "air", "carried" };
	static const char *const MOVES[] = { "hold", "maneuver", "roam" }, *const FIRES[] = { "hold", "return", "atwill" };
	int i, n, v = 0;
	if (f >= FIELD_ON && !u->mine) return 0;
	switch (f)
	{
	case FIELD_INFO: return PushInfoOf(L, u->name);
	case FIELD_OWNER:
		if (!u->player) return 0;
		PushPlayer(L, u->player);
		return 1;
	case FIELD_X: case FIELD_Y: case FIELD_Z: case FIELD_VX: case FIELD_VY: case FIELD_VZ: case FIELD_HEADING:
	{
		double xyz[3] = { 0, 0, 0 }, heading = 0, velocity[3] = { 0, 0, 0 };
		G->place(id, xyz, &heading, velocity);
		lua_pushnumber(L, f == FIELD_HEADING ? heading : f >= FIELD_VX ? velocity[f - FIELD_VX] : xyz[f - FIELD_X]);
		return 1;
	}
	case FIELD_LAYER:
		v = G->layer(id);
		lua_pushstring(L, LAYERS[v == LC_LAYER_AIR ? 1 : v == LC_LAYER_CARRIED ? 2 : 0]);
		return 1;
	case FIELD_HOST:
		if (!(v = G->hostOf(id))) return 0;
		PushUnit(L, v);
		return 1;
	case FIELD_ROLE: case FIELD_HARDPOINT:
	{
		char hardpoint[32] = "";
		const char *role = G->roleOf(id, hardpoint);
		if (f == FIELD_HARDPOINT) role = hardpoint[0] ? hardpoint : NULL;
		if (!role) return 0;
		lua_pushstring(L, role);
		return 1;
	}
	case FIELD_ON: case FIELD_ARMORED: case FIELD_BUSY: case FIELD_BUILDSTANCE: case FIELD_YARDOPEN: case FIELD_BUGGEROFF: case FIELD_FIRESTATE: case FIELD_MOVESTATE:
	{
		static const int GETS[] = { 1, 20, 6, 5, 18, 19, 3, 2 };   /* COB's numbers for them, FIELD_ON on */
		if (!G->get(id, GETS[f - FIELD_ON], &v)) return 0;
		if (f != FIELD_FIRESTATE && f != FIELD_MOVESTATE) { lua_pushboolean(L, v != 0); return 1; }
		if (v < 0 || v > 2) return 0;
		lua_pushstring(L, f == FIELD_FIRESTATE ? FIRES[v] : MOVES[v]);
		return 1;
	}
	case FIELD_ORDER:
	{
		LcOrder o;
		memset(&o, 0, sizeof o);
		if (!G->order(id, &o)) return 0;
		o.kind[sizeof o.kind - 1] = 0;
		lua_createtable(L, 0, 5);
		Text(L, "kind", o.kind);
		if (o.unit) { PushUnit(L, o.unit); lua_setfield(L, -2, "unit"); }
		Number(L, "x", o.x);
		Number(L, "y", o.y);
		Number(L, "z", o.z);
		return 1;
	}
	case FIELD_WEAPONS:
		lua_createtable(L, 3, 0);
		for (i = 1; i <= WG_WEAPONS; i++)
		{
			char name[32];
			if (!G->weaponName(id, i, name)) continue;
			PushHeld(L, "weapon", id, i);
			lua_rawseti(L, -2, i);
		}
		return 1;
	case FIELD_QUEUE:
	{
		static WgQueued q[WG_QUEUE];
		n = G->queue(id, q, WG_QUEUE);
		lua_createtable(L, n, 0);
		for (i = 0; i < n; i++)
		{
			lua_createtable(L, 0, 2);
			Name(L, "name", q[i].name);
			Number(L, "count", q[i].count);
			lua_rawseti(L, -2, i + 1);
		}
		return 1;
	}
	case FIELD_MENU:                            /* nothing for a unit without one */
	{
		static WgUnitValue values[WG_UNIT_MENU];
		n = G->menu(id, values, WG_UNIT_MENU);
		if (n <= 0) return 0;
		lua_createtable(L, 0, n);
		for (i = 0; i < n; i++) { PushValue(L, &values[i]); lua_setfield(L, -2, values[i].name); }
		return 1;
	}
	default:
		lua_pushnumber(L, LongestReload(id));
		return 1;
	}
}

/* What a unit does (upvalue 1), or a field of it. */
static int UnitIndex(lua_State *L)
{
	const int id = IdOf(L, 1);
	const char *key = lua_type(L, 2) == LUA_TSTRING ? lua_tostring(L, 2) : "";
	const LcUnit *u;
	int f;
	lua_pushvalue(L, 2);
	lua_rawget(L, lua_upvalueindex(1));
	if (!lua_isnil(L, -1)) return 1;
	if (!strcmp(key, "id")) { lua_pushinteger(L, id); return 1; }
	if (!(u = Seen(id))) return 0;
	for (f = 0; f < FIELD_COUNT; f++)
		if (!strcmp(UNIT_FIELDS[f], key)) return PushUnitField(L, id, u, f);
	return LcUnitField(L, u, key);
}
static int UnitText(lua_State *L) { lua_pushfstring(L, "unit %d", IdOf(L, 1)); return 1; }

/* Two of one kind are the same thing. */
static int SameHeld(lua_State *L)
{
	const Held *a = (const Held *)lua_touserdata(L, 1), *b = (const Held *)lua_touserdata(L, 2);
	lua_pushboolean(L, a && b && a->id == b->id && a->slot == b->slot);
	return 1;
}

/* weapon.index, .name, .info, .target and .reloadLeft */
static int WeaponIndex(lua_State *L)
{
	const Held *h = (const Held *)lua_touserdata(L, 1);
	const char *key = lua_type(L, 2) == LUA_TSTRING ? lua_tostring(L, 2) : "";
	const LcUnit *u;
	char name[32] = "";
	int other = 0, stock = -1, v;
	if (!strcmp(key, "index")) { lua_pushinteger(L, h->slot); return 1; }
	if (!(u = Seen(h->id)) || !u->mine) return 0;
	if (!strcmp(key, "target"))
	{   /* the unit it aims at, or the point */
		double xyz[3] = { 0, 0, 0 };
		v = G->weaponTarget(h->id, h->slot, &other, xyz);
		if (v == 1) { PushUnit(L, other); return 1; }
		if (v != 2) return 0;
		lua_createtable(L, 0, 3);
		Number(L, "x", xyz[0]);
		Number(L, "y", xyz[1]);
		Number(L, "z", xyz[2]);
		return 1;
	}
	if (!strcmp(key, "reloadLeft"))
	{   /* seconds until it may fire: 0 now, and without end with nothing in its stockpile */
		if ((v = G->weaponReload(h->id, h->slot, &stock)) < 0) return 0;
		lua_pushnumber(L, stock == 0 ? HUGE_VAL : v / 30.0);
		return 1;
	}
	if (strcmp(key, "name") && strcmp(key, "info")) return 0;
	if (!G->weaponName(h->id, h->slot, name)) return 0;
	if (*key == 'i') return PushWeaponInfo(L, name);
	lua_pushstring(L, name);
	return 1;
}

/* unit:ScreenArea() --> x, y, w, h of the ground under it */
static int N_ScreenArea(lua_State *L)
{
	WgRect r;
	luaL_argcheck(L, IsA(L, 1, "unit"), 1, "not a unit");
	if (!Seen(IdOf(L, 1)) || !G->area(IdOf(L, 1), &r)) return 0;
	PushPlace(L, r.x);
	PushPlace(L, r.y);
	PushPlace(L, r.w);
	PushPlace(L, r.h);
	return 4;
}

/* The x and z of the unit at i, or of the point at i and i + 1. 0: the player does not see the unit. */
static int PlaceAt(lua_State *L, int i, double xyz[3])
{
	double heading, velocity[3];
	if (lua_type(L, i) == LUA_TNUMBER)
	{
		xyz[0] = lua_tonumber(L, i);
		xyz[2] = luaL_checknumber(L, i + 1);
		return 1;
	}
	if (!IsA(L, i, "unit")) luaL_argerror(L, i, "a unit, or the x and z of a point, is expected");
	if (!Seen(IdOf(L, i))) return 0;
	G->place(IdOf(L, i), xyz, &heading, velocity);
	return 1;
}
/* unit:DistanceTo(unit), unit:DistanceTo(x, z) --> map pixels over the ground; unit:AngleTo(...) -->
   degrees, as unit.heading counts them. Nothing for a unit that is gone or out of sight. */
static int Between(lua_State *L, int angle)
{
	double from[3], to[3], dx, dz;
	luaL_argcheck(L, IsA(L, 1, "unit"), 1, "not a unit");
	if (!PlaceAt(L, 2, to) || !PlaceAt(L, 1, from)) return 0;
	dx = to[0] - from[0];
	dz = to[2] - from[2];
	lua_pushnumber(L, !angle ? sqrt(dx * dx + dz * dz) : dx || dz ? atan2(dx, dz) * (180 / 3.14159265358979323846) : 0);
	return 1;
}
static int N_DistanceTo(lua_State *L) { return Between(L, 0); }
static int N_AngleTo(lua_State *L) { return Between(L, 1); }

/* What Game.Units asks (facts.h): of the player whose screen this is. */
static int UnitAsked(lua_State *L, int i) { return IsA(L, i, "unit") ? IdOf(L, i) : 0; }
static int UnitsAsked(const LcFilter *f, int *ids, int room) { return f->near_ && !Seen(f->near_) ? 0 : G->units(f, ids, room); }
static int PassesAsked(int id, const LcFilter *f) { return G->passes(id, f); }
static int HostAsked(int id) { return G->hostOf(id); }
static const char *RoleAsked(int id)
{
	char hardpoint[32];
	return G->roleOf(id, hardpoint);
}
static void TypeAsked(int id, char name[32])
{
	const LcUnit *u = Seen(id);
	Copy(name, 32, u ? u->name : "");
}
static void PushAsked(lua_State *L, const int *ids, int count)
{
	int i;
	lua_createtable(L, count, 0);
	for (i = 0; i < count; i++) { PushUnit(L, ids[i]); lua_rawseti(L, -2, i + 1); }
}
static int T_Units(lua_State *L)
{
	LcUnitsHost h = { NULL, "unit", 1, UnitAsked, UnitsAsked, PassesAsked, HostAsked, RoleAsked, TypeAsked, PushAsked };
	h.facts = &G->facts;
	return LcUnitsCall(L, &h);
}
static int T_Unit(lua_State *L)
{
	const double id = luaL_checknumber(L, 1);
	if (!(id >= 1 && id < 65536 && id == floor(id)) || !Seen((int)id)) return 0;
	PushUnit(L, (int)id);
	return 1;
}

/* ---- Game's own fields, Game.screen's and Game.mouse's */

static int PushFeature(lua_State *L)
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

static const char *const GAME_FIELDS[] = { "time", "paused", "waterLevel", "me", "screen", "mouse", NULL };
static const char *const SCREEN_FIELDS[] = { "w", "h", "scale", "time", "clock", "frameRate", NULL };
static const char *const MOUSE_FIELDS[] = { "x", "y", "unit", "feature", "button", NULL };
static int FieldAt(lua_State *L, const char *const *fields)
{
	const char *key = lua_type(L, 2) == LUA_TSTRING ? lua_tostring(L, 2) : "";
	int i;
	for (i = 0; fields[i]; i++) if (!strcmp(fields[i], key)) return i;
	return -1;
}

static int GameIndex(lua_State *L)
{
	const int f = FieldAt(L, GAME_FIELDS);
	switch (f)
	{
	case 0: lua_pushnumber(L, G->gameTime()); return 1;
	case 1: lua_pushboolean(L, G->paused()); return 1;
	case 2: lua_pushnumber(L, G->waterLevel()); return 1;
	case 3:
		if (!Me()) return 0;
		PushPlayer(L, Me());
		return 1;
	case 4: case 5: lua_getfield(L, LUA_REGISTRYINDEX, GAME_FIELDS[f]); return 1;
	default: return 0;
	}
}
static int GameNew(lua_State *L)
{
	const int f = FieldAt(L, GAME_FIELDS);
	if (f >= 0) return luaL_error(L, "Game.%s is the game's: a widget reads it", GAME_FIELDS[f]);
	lua_settop(L, 3);
	lua_rawset(L, 1);
	return 0;
}

static int ScreenIndex(lua_State *L)
{
	SYSTEMTIME t;
	switch (FieldAt(L, SCREEN_FIELDS))
	{
	case 0: PushPlace(L, s_screenW); return 1;
	case 1: PushPlace(L, s_screenH); return 1;
	case 2: lua_pushnumber(L, s_scale); return 1;
	case 3: lua_pushnumber(L, s_now); return 1;
	case 4:
		GetLocalTime(&t);
		lua_createtable(L, 0, 3);
		Number(L, "hour", t.wHour);
		Number(L, "minute", t.wMinute);
		Number(L, "second", t.wSecond);
		return 1;
	case 5: lua_pushnumber(L, s_frameRate); return 1;
	default: return 0;
	}
}

static int ButtonUnderMouse(lua_State *L);
static int MouseIndex(lua_State *L)
{
	const int f = FieldAt(L, MOUSE_FIELDS);
	int x, y;
	switch (f)
	{
	case 0: case 1:
		G->mousePosition(&x, &y);
		PushPlace(L, f ? y : x);
		return 1;
	case 2:
		if (!Seen(x = G->unitUnderMouse())) return 0;
		PushUnit(L, x);
		return 1;
	case 3: return PushFeature(L);
	case 4: return ButtonUnderMouse(L);
	default: return 0;
	}
}

/* A write to what is the game's. Upvalue 1: what it is. */
static int ReadOnly(lua_State *L)
{
	return luaL_error(L, "%s.%s is the game's: a widget reads it", lua_tostring(L, lua_upvalueindex(1)), lua_type(L, 2) == LUA_TSTRING ? lua_tostring(L, 2) : "?");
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
	BeA(L, "button");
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

static int T_BuildButtons(lua_State *L)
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

/* self:Send(unit, name, value) --> true when the unit's script is told (script:Message) */
static int T_Send(lua_State *L)
{
	WgUnitValue v;
	size_t n;
	const char *name;
	const int type = lua_type(L, 4);
	Own(L);
	luaL_argcheck(L, IsA(L, 2, "unit"), 2, "a unit is expected");
	name = luaL_checklstring(L, 3, &n);
	luaL_argcheck(L, n >= 1 && n < sizeof v.name && !memchr(name, 0, n), 3, "a name of 1 to 31 bytes is expected");
	luaL_argcheck(L, type == LUA_TBOOLEAN || type == LUA_TNUMBER || type == LUA_TSTRING, 4, "true, false, a number or a text is expected");
	memset(&v, 0, sizeof v);
	Copy(v.name, sizeof v.name, name);
	if (type == LUA_TBOOLEAN) v.is = lua_toboolean(L, 4) ? WG_VALUE_TRUE : WG_VALUE_FALSE;
	else if (type == LUA_TNUMBER)
	{
		v.is = WG_VALUE_NUMBER;
		v.number = lua_tonumber(L, 4);
		luaL_argcheck(L, v.number > -1e15 && v.number < 1e15, 4, "a number is expected");
	}
	else
	{
		const char *text = lua_tolstring(L, 4, &n);
		luaL_argcheck(L, n < sizeof v.text && !memchr(text, 0, n), 4, "a text of up to 32 bytes is expected");
		v.is = WG_VALUE_TEXT;
		Copy(v.text, sizeof v.text, text);
	}
	if (!s_mayMenu) return luaL_error(L, "a widget can send to a unit once for one key or click of the player, inside KeyDown, MouseDown or MouseUp");
	s_mayMenu = 0;
	lua_pushboolean(L, G->send(IdOf(L, 2), &v));
	return 1;
}

static int T_KeepOrders(lua_State *L)
{
	Own(L);
	if (!s_drawing) return luaL_error(L, "self:KeepOrders belongs in Draw");
	Self(L)->keepsOrders = 1;
	lua_pushboolean(L, G->hasOrders());
	return 1;
}

/* button.image, and what a button does (upvalue 1) */
static int ButtonIndex(lua_State *L)
{
	lua_pushvalue(L, 2);
	lua_rawget(L, lua_upvalueindex(1));
	if (!lua_isnil(L, -1)) return 1;
	return lua_type(L, 2) == LUA_TSTRING && !strcmp(lua_tostring(L, 2), "image") ? ButtonImage(L) : 0;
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

/* Game.mouse.button: on TA's panel, or on an area a widget gave to the button */
static int ButtonUnderMouse(lua_State *L)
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

/* button:Press([right]) */
static int B_Press(lua_State *L)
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
	const char *key = luaL_checkstring(L, 2);
	if (!*key || strlen(key) > 60 || strspn(key, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_. -") != strlen(key))
		luaL_argerror(L, 2, "the name of a saved value is 1 to 60 letters, digits, spaces, dots, - and _");
	if (!_stricmp(key, "enabled")) luaL_argerror(L, 2, "the HUD settings keep whether the widget is on as \"enabled\"");
	return key;
}

/* self:Save(name, value) */
static int T_Save(lua_State *L)
{
	char value[1024];
	const char *key;
	size_t len;
	Own(L);
	key = SaveName(L);
	switch (lua_type(L, 3))
	{
	case LUA_TNIL: value[0] = 0; break;
	case LUA_TBOOLEAN: _snprintf(value, sizeof value, "b%d", lua_toboolean(L, 3)); break;
	case LUA_TNUMBER: _snprintf(value, sizeof value, "n%.14g", lua_tonumber(L, 3)); break;
	case LUA_TSTRING:
		lua_tolstring(L, 3, &len);
		if (len > 1000 || strlen(lua_tostring(L, 3)) != len || strpbrk(lua_tostring(L, 3), "\r\n"))
			return luaL_argerror(L, 3, "a saved text is one line of at most 1000 letters");
		_snprintf(value, sizeof value, "s%s", lua_tostring(L, 3));
		break;
	default: return luaL_argerror(L, 3, "only texts, numbers, true, false and nil can be saved");
	}
	G->save(Self(L)->file, key, value);
	return 0;
}
/* self.saved.NAME */
static int SavedIndex(lua_State *L)
{
	char value[1024];
	if (!G->load(Self(L)->file, SaveName(L), value, sizeof value) || !value[0]) return 0;
	if (value[0] == 'n') lua_pushnumber(L, atof(value + 1));
	else if (value[0] == 'b') lua_pushboolean(L, value[1] == '1');
	else lua_pushstring(L, value + 1);
	return 1;
}

static int T_Log(lua_State *L)
{
	Log("[Widgets] %s: %s", Self(L)->name[0] ? Self(L)->name : Self(L)->file, LcLine(L));
	return 0;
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
	bad = LcLoadText(L, data, size, path);
	G->release(data);
	if (bad) return lua_error(L);
	lua_call(L, 0, 1);
	return 1;
}

/* ---- Game.Widget: the file's one description of itself */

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
	if (w->self) return luaL_error(L, "Game.Widget can be called once in a file");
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
	RawField(L, 1, "saved");
	if (!lua_isnil(L, -1)) return luaL_error(L, "self.saved is the game's: a widget reads it, and self:Save changes it");
	lua_settop(L, 1);
	BeA(L, "widget");
	lua_pushvalue(L, 1);
	w->self = luaL_ref(L, LUA_REGISTRYINDEX);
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
			PushImage(L, id, 0, 0, "");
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

/* A widget's own table: `saved` stays the game's. */
static int WidgetNew(lua_State *L)
{
	if (lua_type(L, 2) == LUA_TSTRING && !strcmp(lua_tostring(L, 2), "saved"))
		return luaL_error(L, "self.saved is the game's: a widget reads it, and self:Save changes it");
	lua_settop(L, 3);
	lua_rawset(L, 1);
	return 0;
}
static int SavedNew(lua_State *L) { return luaL_error(L, "self.saved is the game's: a widget reads it, and self:Save changes it"); }

static const luaL_Reg LIBRARY[] = {
	{ "Widget", T_Widget }, { "Include", T_Include }, { "Log", T_Log }, { "Color", T_Color }, { "Inside", T_Inside }, { "TextSize", T_TextSize },
	{ "Part", T_Part }, { "MapImage", T_MapImage }, { "PanelButtons", T_PanelButtons }, { "BuildButtons", T_BuildButtons },
	{ "Unit", T_Unit }, { "Units", T_Units }, { "UnitInfo", T_UnitInfo }, { "WeaponInfo", T_WeaponInfo },
	{ "Player", T_Player }, { "Players", T_Players }, { NULL, NULL } };
static const luaL_Reg WIDGET[] = {
	{ "DrawBox", T_DrawBox }, { "DrawLine", T_DrawLine }, { "DrawCircle", T_DrawCircle }, { "DrawText", T_DrawText },
	{ "DrawImage", T_DrawImage }, { "DrawAnimation", T_DrawAnimation }, { "DrawPanel", T_DrawPanel }, { "DrawCameraBox", T_DrawCameraBox },
	{ "Cover", T_Cover }, { "PlaceMinimap", T_PlaceMinimap }, { "PlaceButton", T_PlaceButton },
	{ "Redraw", T_Redraw }, { "KeepOrders", T_KeepOrders }, { "Save", T_Save }, { "Send", T_Send }, { NULL, NULL } };
static const luaL_Reg UNIT[] = { { "DistanceTo", N_DistanceTo }, { "AngleTo", N_AngleTo }, { "ScreenArea", N_ScreenArea }, { NULL, NULL } };
static const luaL_Reg BUTTON[] = { { "Press", B_Press }, { NULL, NULL } };
static const luaL_Reg IMAGE[] = { { "Frame", I_Frame }, { NULL, NULL } };

/* ---------------------------------------------------------------------------------- loading */

static void Functions(lua_State *L, const luaL_Reg *list)       /* a table of them, on the stack */
{
	lua_newtable(L);
	for (; list->name; list++) { lua_pushcfunction(L, list->func); lua_setfield(L, -2, list->name); }
}

/* The metatable of a kind of thing, in the registry under its name; scripts neither see nor replace
   it. index is given what is on the stack as its upvalue, and writes go to `write`, or are errors
   that say `what`. */
static void Meta(lua_State *L, const char *kind, lua_CFunction index, lua_CFunction write, const char *what, lua_CFunction text)
{
	lua_pushcclosure(L, index, 1);
	lua_createtable(L, 0, 5);
	lua_insert(L, -2);
	lua_setfield(L, -2, "__index");
	if (write) lua_pushcfunction(L, write);
	else
	{
		lua_pushstring(L, what);
		lua_pushcclosure(L, ReadOnly, 1);
	}
	lua_setfield(L, -2, "__newindex");
	if (text)
	{
		lua_pushcfunction(L, text);
		lua_setfield(L, -2, "__tostring");
		lua_pushcfunction(L, SameHeld);
		lua_setfield(L, -2, "__eq");
	}
	lua_pushboolean(L, 0);
	lua_setfield(L, -2, "__metatable");
	lua_setfield(L, LUA_REGISTRYINDEX, kind);
}

static int Plain(lua_State *L)                  /* a table a widget is given may be written to */
{
	lua_settop(L, 3);
	lua_rawset(L, 1);
	return 0;
}

static int Prepare(lua_State *L)
{
	LcOpenLibraries(L);
	lua_newtable(L);
	lua_setfield(L, LUA_REGISTRYINDEX, "infos");
	Functions(L, UNIT);
	Meta(L, "unit", UnitIndex, NULL, "unit", UnitText);
	lua_pushnil(L);
	Meta(L, "player", PlayerIndex, NULL, "player", PlayerText);
	lua_pushnil(L);
	Meta(L, "shared", SharedIndex, NULL, "player.shared", NULL);
	lua_pushnil(L);
	Meta(L, "weapon", WeaponIndex, NULL, "weapon", NULL);
	lua_pushnil(L);
	Meta(L, "info", InfoIndex, Plain, NULL, NULL);
	Functions(L, BUTTON);
	Meta(L, "button", ButtonIndex, Plain, NULL, NULL);
	Functions(L, IMAGE);
	Meta(L, "image", ImageIndex, NULL, "image", NULL);
	/* Game.screen and Game.mouse: one table each, which has nothing itself */
	lua_pushnil(L);
	Meta(L, "screen of", ScreenIndex, NULL, "Game.screen", NULL);
	lua_newtable(L);
	BeA(L, "screen of");
	lua_setfield(L, LUA_REGISTRYINDEX, "screen");
	lua_pushnil(L);
	Meta(L, "mouse of", MouseIndex, NULL, "Game.mouse", NULL);
	lua_newtable(L);
	BeA(L, "mouse of");
	lua_setfield(L, LUA_REGISTRYINDEX, "mouse");
	/* self: the widget's functions, with self.saved among them */
	lua_pushnil(L);
	Meta(L, "saved", SavedIndex, SavedNew, NULL, NULL);
	lua_createtable(L, 0, 3);
	Functions(L, WIDGET);
	lua_newtable(L);
	BeA(L, "saved");
	lua_setfield(L, -2, "saved");
	lua_setfield(L, -2, "__index");
	lua_pushcfunction(L, WidgetNew);
	lua_setfield(L, -2, "__newindex");
	lua_pushboolean(L, 0);
	lua_setfield(L, -2, "__metatable");
	lua_setfield(L, LUA_REGISTRYINDEX, "widget");

	Functions(L, LIBRARY);
	lua_pushnil(L);
	Meta(L, "game", GameIndex, GameNew, NULL, NULL);
	BeA(L, "game");
	lua_setglobal(L, "Game");
	lua_pushcfunction(L, T_Log);
	lua_setglobal(L, "print");
	return 0;
}

/* Reads the file and runs it once, which describes the widget. Activate and the images wait. */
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
	w->L = LcNewState(&w->guard, MEMORY_LIMIT, "ran for over a second and was stopped");
	if (!w->L) { G->release(data); Fail(w, "loading", "out of memory"); return; }
	lua_atpanic(w->L, Panic);
	lua_pushcfunction(w->L, Prepare);
	if (!Call(w, 0, 0)) { G->release(data); Fail(w, "loading", lua_tostring(w->L, -1)); return; }
	lua_settop(w->L, 0);
	bad = LcLoadText(w->L, data, size, w->file);
	G->release(data);
	if (bad || !Call(w, 0, 0)) { Fail(w, "loading", lua_tostring(w->L, -1)); return; }
	if (!w->self) { Fail(w, "loading", "the file never called Game.Widget"); return; }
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
	if (!s_started)
	{
		s_started = 1;
		Log("[Widgets] %s, widgets are Lua 5.1", LUAJIT_VERSION);
	}
	WgHostStop();
	LoadAll();
	return s_count;
}

static void StopWidget(Widget *w)
{
	if (w->state == WG_RUNNING && Push(w, F_DEACTIVATE)) Run(w, F_DEACTIVATE, 0, 0);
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
{   /* from waiting to running: files, Activate */
	if (!w->filesLoaded)
	{
		lua_settop(w->L, 0);
		lua_pushcfunction(w->L, LoadFiles);
		if (!Call(w, 0, 0)) { Fail(w, "loading its files", lua_tostring(w->L, -1)); return; }
		w->filesLoaded = 1;
	}
	if (Push(w, F_ACTIVATE) && !Run(w, F_ACTIVATE, 0, 0)) return;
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
			if (Push(w, F_RESIZED))
			{
				PushPlace(w->L, screenW);
				PushPlace(w->L, screenH);
				if (!Run(w, F_RESIZED, 2, 0)) continue;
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
		s_mayMenu = what == WG_UP;                  /* a slider is set where it is let go */
		MouseTo(w, what == WG_UP ? F_UP : F_MOVE, x, y, button);
		s_mayMenu = 0;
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
		s_mayPress = s_mayMenu = may;
		taken = MouseTo(w, what == WG_DOWN ? F_DOWN : F_WHEEL, x, y, button);
		may = s_mayPress && s_mayMenu;
		s_mayPress = s_mayMenu = 0;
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
		s_mayPress = s_mayMenu = may;
		if (Run(w, f, 4, 1)) { taken = lua_toboolean(w->L, -1); lua_settop(w->L, 0); }
		may = s_mayPress && s_mayMenu;
		s_mayPress = s_mayMenu = 0;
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
	info->memory = w->guard.memory + w->imageMemory;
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
