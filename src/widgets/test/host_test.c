/* The widget host without the game: loads the widgets of a folder, runs frames with made-up game
   values and writes the last one as a picture. host_test.py builds and runs it.
     host_test.exe <folder> <frames> <out.ppm> [on=FILE ...] [down=X,Y] [key=NAME] [parts=N] [menu=N] [scale=X] */
#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../host.h"

enum { W = 1024, H = 600 };
static unsigned char s_screen[W * H], s_map[126 * 100], s_panel[128 * 352], s_palette[1024];
static char s_folder[MAX_PATH];
static struct { char key[200], value[1100]; } s_saved[200];
static int s_savedCount, s_presses;

static void WG LogLine(const char *line) { puts(line); fflush(stdout); }
static void *WG Read(const char *path, size_t *size)
{
	char full[MAX_PATH * 2];
	FILE *f;
	void *data;
	long n;
	sprintf(full, "%s/%s", s_folder, path + strlen("widgets/"));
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
static void WG Release(void *data) { free(data); }

/* "lent.gaf" is in the game's memory, as TA's loader leaves it, but not in frames 4 to 6. Then it is
   there again at another address, and what was there before may not be touched. */
static int s_frame, s_lentNow = -1;
static unsigned char *s_lent;
static size_t s_lentSize;
static void Rebase(unsigned char *d, size_t at) { *(unsigned *)(d + at) += (unsigned)d; }
static const void *WG LoadedGaf(const char *path, size_t *size)
{
	const int lent = !strcmp(path, "widgets/lent.gaf") ? s_frame < 4 ? 1 : s_frame < 7 ? 0 : 2 : 0;
	void *file = Read(path, size);
	unsigned char *d;
	unsigned i, k, l;
	if (!file) { *size = 0; return NULL; }
	if (strcmp(path, "widgets/lent.gaf")) { free(file); return NULL; }
	if (lent != s_lentNow)
	{
		if (s_lent) VirtualFree(s_lent, 0, MEM_RELEASE);
		s_lent = NULL;
		s_lentNow = lent;
		if (lent)
		{   /* up against the end of its pages, so that one byte too many is a fault */
			const size_t pages = (*size + 4095) & ~4095u;
			unsigned char *room = (unsigned char *)VirtualAlloc(NULL, pages + 4096, MEM_RESERVE, PAGE_READWRITE);
			VirtualAlloc(room, pages, MEM_COMMIT, PAGE_READWRITE);
			s_lent = room;
			d = room + pages - *size;
			memcpy(d, file, *size);
			for (i = 0; i < *(unsigned *)(d + 4); i++)
			{
				unsigned char *seq;
				if (*(unsigned *)(d + 12 + i * 4) >= *size) continue;
				Rebase(d, 12 + i * 4);
				seq = *(unsigned char **)(d + 12 + i * 4);
				for (k = 0; k < *(unsigned short *)seq; k++)
				{
					unsigned char *frame = d + *(unsigned *)(seq + 40 + k * 8);
					unsigned char **layers;
					*(unsigned char **)(seq + 40 + k * 8) = frame;
					*(unsigned *)(frame + 16) += (unsigned)d;
					layers = *(unsigned char ***)(frame + 16);
					for (l = 0; l < frame[10]; l++)
					{
						layers[l] += (unsigned)d;
						*(unsigned *)(layers[l] + 16) += (unsigned)d;
					}
				}
			}
			s_lentSize = *size;
		}
	}
	free(file);
	return lent ? s_lent + ((s_lentSize + 4095) & ~4095u) - s_lentSize : NULL;
}
static void WG List(void (WG *each)(void *, const char *), void *context)
{
	char pattern[MAX_PATH * 2], name[MAX_PATH * 2];
	WIN32_FIND_DATAA found;
	HANDLE h;
	sprintf(pattern, "%s/*.lua", s_folder);
	h = FindFirstFileA(pattern, &found);
	if (h == INVALID_HANDLE_VALUE) return;
	do { sprintf(name, "widgets/%s", found.cFileName); each(context, name); } while (FindNextFileA(h, &found));
	FindClose(h);
}
static int WG Load(const char *widget, const char *key, char *out, size_t size)
{
	char full[200];
	int i;
	_snprintf(full, sizeof full, "%s|%s", widget, key);
	for (i = 0; i < s_savedCount; i++)
		if (!strcmp(s_saved[i].key, full)) { _snprintf(out, size, "%s", s_saved[i].value); return 1; }
	return 0;
}
static void WG Save(const char *widget, const char *key, const char *value)
{
	int i;
	_snprintf(s_saved[s_savedCount].key, 200, "%s|%s", widget, key);
	for (i = 0; strcmp(s_saved[i].key, s_saved[s_savedCount].key); i++) {}
	strcpy(s_saved[i].value, value);
	if (i == s_savedCount) s_savedCount++;
}
static double s_time;
static double WG GameTime(void) { return 754 + s_time; }
static int WG Paused(void) { return 0; }
static double WG WaterLevel(void) { return 40; }
/* me, an ally whose rates are not known yet, and an enemy with an economy the host is told not to show;
   before them, the seat a replay is watched from */
static int WG Players(LcPlayer *p, int max)
{
	const LcResource r = { 620, 1000, 14.5, 22 };
	int i;
	p->id = 7;
	strcpy(p->name, "Watcher");
	p->notInGame = 1;
	p++;
	for (i = 0; i < 3 && i < max - 1; i++)
	{
		p[i].id = i ? i + 2 : 1;
		strcpy(p[i].name, i == 2 ? "" : i ? "Ally" : "Player");
		strcpy(p[i].side, i ? "CORE" : "ARM");
		strcpy(p[i].prefix, i ? "cor" : "ARM");
		p[i].color = 0x1747E7;
		p[i].relation = LC_ME + i;
		p[i].ai = i == 2;
		p[i].alive = i != 2;
		p[i].kills = 12 + i;
		p[i].losses = 5;
		p[i].seesEconomy = i != 2;
		p[i].knowsRates = i != 1;
		p[i].metal = p[i].energy = r;
	}
	return i + 1;
}
/* 7: a lab of mine, a drone in the dock of 8; 9: an enemy's. All at 100 + id, 5, 200 + id; 10 is not seen. */
static int WG Unit(int id, LcUnit *u)
{
	if (id < 7 || id > 9) return 0;
	u->id = id;
	u->player = id == 9 ? 4 : 1;
	strcpy(u->name, "armlab");
	strcpy(u->title, "Kbot Lab");
	u->mine = u->seesEconomy = id != 9;
	u->seesHealth = 1;
	u->health = 1830; u->maxHealth = 2400; u->kills = 3;
	u->progress = 1;
	u->metalUse = 5.2; u->energyUse = 61; u->energyMake = 0;
	strcpy(u->building, "ARMPW");
	u->buildProgress = 0.4;
	return 1;
}
static int WG Passes(int id, const LcFilter *f)
{
	const int owner = id == 9 ? LC_OWNER_ENEMY : LC_OWNER_ME;
	if (!(owner & (f->owners ? f->owners : LC_OWNER_ME))) return 0;
	if (f->name[0] && _stricmp(f->name, "ARMLAB")) return 0;
	if (f->category[0] && _stricmp(f->category, "PLANT")) return 0;
	if (f->selected && (f->selected == LC_SELECTED) != (id == 7)) return 0;
	return !f->builtBy || (f->builtBy == 8 && id == 7);
}
static int WG Units(const LcFilter *f, int *ids, int room)
{
	int id, n = 0;
	for (id = 7; id <= 9; id++)
		if (Passes(id, f)) { if (n < room) ids[n] = id; n++; }
	return n;
}
static void WG PlaceOf(int id, double xyz[3], double *heading, double velocity[3])
{
	int i;
	xyz[0] = 100 + id; xyz[1] = 5; xyz[2] = 200 + (id == 9 ? 9 : 7);
	for (i = 0; i < 3; i++) velocity[i] = i + 1;
	*heading = 45;
}
static int WG Layer(int id) { return id == 7 ? LC_LAYER_CARRIED : id == 8 ? LC_LAYER_AIR : LC_LAYER_GROUND; }
static int WG HostOf(int id) { return id == 7 ? 8 : 0; }
static const char *WG RoleOf(int id, char hardpoint[32])
{
	hardpoint[0] = 0;
	if (id != 7) return NULL;
	strcpy(hardpoint, "dock1");
	return "drone";
}
static void NotMine(const char *what, int id) { if (id == 9) printf("asked %s of an enemy\n", what); }
static int WG Order(int id, LcOrder *o)
{
	NotMine("the order", id);
	strcpy(o->kind, "Moving");
	o->unit = 9; o->x = 10; o->y = 20; o->z = 30;
	return 1;
}
static int WG Get(int id, int what, int *value) { NotMine("a GET", id); *value = what == 1 || what == 3 ? 1 : what == 2 ? 2 : 0; return 1; }
static int WG WeaponName(int id, int slot, char name[32])
{
	NotMine("a weapon", id);
	if (slot != 1 && slot != 3) return 0;
	strcpy(name, "LIGHTLASER");
	return 1;
}
static int WG WeaponTarget(int id, int slot, int *other, double xyz[3])
{
	NotMine("a target", id);
	*other = 9;
	xyz[0] = 1; xyz[1] = 2; xyz[2] = 3;
	return slot == 1 ? 1 : 2;
}
static int WG WeaponReload(int id, int slot, int *stock) { NotMine("a reload", id); *stock = slot == 1 ? -1 : 0; return 15; }
static int WG Queue(int id, WgQueued *q, int max) { NotMine("the queue", id); strcpy(q->name, "armpw"); q->count = 5; return 1; }
static int WG Shared(const char *name, WgUnitValue *v) { v->is = LC_VALUE_TRUE; return !strcmp(name, "alarm"); }
static int WG WeaponInfo(const char *name, LcWeaponInfo *w)
{
	if (_stricmp(name, "LIGHTLASER")) return 0;
	strcpy(w->name, "LIGHTLASER");
	w->range = 180;
	w->reload = 2;
	return 1;
}
static int WG UnitUnderMouse(void) { return 7; }
static int WG FeatureUnderMouse(WgFeature *f)
{
	strcpy(f->name, "ARMPW_DEAD");
	strcpy(f->title, "Peewee Wreckage");
	f->reclaimable = f->hasValue = 1;
	f->metal = 34;
	return 1;
}
static int WG UnitArea(int id, WgRect *at)
{
	const WgRect r = { 300, 200, 96, 96 };
	*at = r;
	return id == 7;
}
static const struct { const char *type, *side; int flies, range, mobile; double metal; } TYPES[] = {
	{ "ARMLAB", "ARM", 0, 0, 0, 600 }, { "armpw", "ARM", 0, 180, 1, 53 }, { "ARMBRTHA", "ARM", 0, 4600, 0, 4184 },
	{ "", "", 0, 0, 0, 0 }, { "CORAK", "CORE", 0, 200, 1, 53 }, { "ARMFIG", "ARM", 1, 600, 1, 121 }, { "CORINT", "CORE", 0, 4700, 0, 4286 } };
static int WG InfoCount(void) { return sizeof TYPES / sizeof TYPES[0]; }
static int WG InfoAt(int i, LcUnitInfo *t)
{
	if (!*TYPES[i].type) return 0;
	strcpy(t->name, TYPES[i].type);
	strcpy(t->side, TYPES[i].side);
	t->flies = TYPES[i].flies;
	t->range = TYPES[i].range;
	t->armed = t->range > 0;
	t->mobile = TYPES[i].mobile;
	t->metal = TYPES[i].metal;
	t->builds = !i;
	t->makes = i ? 0 : -1;
	return 1;
}
static int WG TypeBuilds(const char *builder, const char *type)
{
	if (_stricmp(builder, "ARMLAB")) return 0;
	return !type ? 1 : !_stricmp(type, "ARMPW");
}
static int WG UnitInfo(const char *type, LcUnitInfo *t)
{
	int i;
	for (i = 0; i < InfoCount(); i++)
		if (*type && !_stricmp(TYPES[i].type, type)) return InfoAt(i, t);
	if (strncmp(type, "ARM", 3) && strcmp(type, "MOVE")) return 0;
	strcpy(t->name, type);
	strcpy(t->title, "Peewee");
	strcpy(t->description, "Infantry Kbot");
	t->metal = 53; t->energy = 697; t->buildTime = 1420; t->health = 400;
	return 1;
}
static int WG UnitSprite(const char *type, char *path, size_t size)
{
	if (strcmp(type, "MOVE")) return 0;
	_snprintf(path, size, "widgets/art.gaf");
	return 1;
}
static WgImage *WG UnitPicture(const char *type) { return NULL; }
static int WG Buttons(WgButton *b, int max, char *panel, size_t size)
{
	static const char *const orders[] = { "ARMMOVE", "ARMATTACK", "ARMSTOP", "ARMPATROL", "ARMGUARD", "ARMRECLAIM" };
	int i, n = 0;
	_snprintf(panel, size, "ARMLAB1.GUI");
	for (i = 0; i < 12; i++, n++)
	{
		const int build = i < 6;
		memset(&b[n], 0, sizeof b[n]);
		b[n].id = i + 1;
		b[n].kind = build ? WG_BUTTON_BUILD : WG_BUTTON_ORDER;
		b[n].w = 64; b[n].h = build ? 64 : 20;
		b[n].x = i % 2 * 64; b[n].y = build ? 30 + i / 2 * 64 : 230 + (i - 6) / 2 * 22;
		b[n].disabled = i == 4;
		b[n].queued = i == 1 ? 5 : 0;
		if (build) { sprintf(b[n].name, "ARMU%d", i); strcpy(b[n].unit, b[n].name); }
		else { strcpy(b[n].name, orders[i - 6]); strcpy(b[n].text, orders[i - 6] + 3); b[n].key = orders[i - 6][3]; }
	}
	return n;
}
static int WG ButtonPixels(int id, const char *name, WgPixels *p)
{
	const int i = id - 1;
	p->bits = s_panel + (i < 6 ? (30 + i / 2 * 64) : 230 + (i - 6) / 2 * 22) * 128 + i % 2 * 64;
	p->pitch = 128;
	p->w = 64; p->h = i < 6 ? 64 : 20;
	return 1;
}
static void WG PressButton(int id, const char *name, int right) { s_presses++; printf("pressed %d %s%s\n", id, name, right ? " right" : ""); }
static int WG OriginalArea(int part, WgRect *at)
{
	const WgRect r = { 128, 568, 896, 32 };
	*at = r;
	return part == WG_BOTTOMBAR;
}
static int WG HoveredButton(char *name, size_t size) { _snprintf(name, size, "ARMU1"); return 2; }
static int WG MinimapPixels(WgPixels *p) { p->bits = s_map; p->pitch = 126; p->w = 126; p->h = 100; return 1; }
/* the map's proportions, half the room: as small as the test can check */
static int WG MegamapPixels(int w, int h, WgPixels *p)
{
	if (w < 2 || h < 2 || w / 2 > 126 || h / 2 > 100) return 0;
	p->bits = s_map; p->pitch = 126; p->w = w / 2; p->h = h / 2;
	return 1;
}
static int WG CameraBox(double *l, double *t, double *r, double *b) { *l = 0.3; *t = 0.4; *r = 0.5; *b = 0.6; return 1; }
static void WG MousePosition(int *x, int *y) { *x = 100; *y = 100; }
static int s_menuSize = 30;
static int WG BuildMenu(WgButton *b, int max, int *whole)
{
	int i;
	for (i = 0; i < s_menuSize && i < max; i++)
	{
		memset(&b[i], 0, sizeof b[i]);
		b[i].id = WG_MENU_ID + i + 1;
		b[i].kind = WG_BUTTON_BUILD;
		sprintf(b[i].name, "ARMU%d", i);
		strcpy(b[i].unit, b[i].name);
		b[i].page = i / 6 + 1;
		b[i].x = i % 2 * 64; b[i].y = i % 6 / 2 * 64; b[i].w = b[i].h = 64;
		b[i].queued = i == 1 ? 5 : 0;
		b[i].held = i == 2;
		b[i].key = i == 4 ? 'U' : 0;
	}
	*whole = 1;
	return i;
}
static void WG PressMenu(int id, int right) { s_presses++; printf("pressed menu %d%s\n", id - WG_MENU_ID, right ? " right" : ""); }
static int s_kept;
static int WG HasOrders(void) { return 1; }
static int WG Menu(int id, WgUnitValue *out, int max)
{
	static const WgUnitValue values[] = { { "rebuild", LC_VALUE_TRUE }, { "away", LC_VALUE_FALSE }, { "aa", LC_VALUE_NUMBER, 12.5 }, { "flames", LC_VALUE_TEXT, 0, "shapes" } };
	int i;
	NotMine("the menu", id);
	if (id != 7) return 0;
	for (i = 0; i < 4 && i < max; i++) out[i] = values[i];
	return i;
}
static int WG Send(int id, const WgUnitValue *v)
{
	printf("sent to %d %s %d %g %s\n", id, v->name, v->is, v->number, v->text);
	return strcmp(v->name, "nobody") != 0;
}
static void WG KeepOrders(int on) { s_kept = on; }

/* What the drawing says it is about to write on (WgSurface::touch), against what it then changes. */
static unsigned char s_told[W * H];
static int s_late;
static unsigned char Ground(int x, int y) { return (unsigned char)((x / 32 + y / 32) % 2 ? 1 * 36 + 2 * 6 + 1 : 1 * 36 + 1 * 6 + 0); }
static int WG Touch(const WgSurface *s, int left, int top, int w, int h, int how)
{
	int x, y;
	if (how == WG_LOOK) return 1;
	for (y = top; y < top + h; y++)
		for (x = left; x < left + w; x++)
		{
			if (!s_told[y * W + x] && s->bits[y * W + x] != Ground(x, y)) s_late++;
			s_told[y * W + x] = 1;
		}
	return 1;
}

int main(int argc, char **argv)
{
	static const WgGame game = { LogLine, Read, Release, LoadedGaf, List, Load, Save, GameTime, Paused, WaterLevel, { UnitInfo, InfoCount, InfoAt, TypeBuilds, WeaponInfo },
		Players, Unit, Units, Passes, PlaceOf, Layer, HostOf, RoleOf, UnitArea, Order, Get, WeaponName, WeaponTarget, WeaponReload, Queue, Menu, Send, Shared, UnitUnderMouse, FeatureUnderMouse,
		UnitSprite, UnitPicture, Buttons, ButtonPixels, PressButton, HoveredButton, MinimapPixels, MegamapPixels, CameraBox, MousePosition, OriginalArea,
		BuildMenu, PressMenu, HasOrders, KeepOrders };
	const WgSurface s = { s_screen, W, 0, 0, W, H, 0, 0, Touch };
	const int frames = atoi(argv[2]);
	int i, x, y, parts = WG_ALLPARTS;
	double scale = 1;
	WgArea areas[256];
	FILE *f;
	unsigned short cw = 0;

	strcpy(s_folder, argv[1]);
	/* a 6x6x6 cube and a grey ramp */
	for (i = 0; i < 216; i++) { s_palette[i * 4] = i / 36 * 51; s_palette[i * 4 + 1] = i / 6 % 6 * 51; s_palette[i * 4 + 2] = i % 6 * 51; }
	for (; i < 256; i++) s_palette[i * 4] = s_palette[i * 4 + 1] = s_palette[i * 4 + 2] = (i - 216) * 6;
	WgSetPalette(s_palette);
	for (i = 0; i < sizeof s_map; i++) s_map[i] = (unsigned char)(i / 126 / 10 * 6 + i % 126 / 21);
	for (i = 0; i < sizeof s_panel; i++) s_panel[i] = (unsigned char)(216 + (i / 128 + i % 128) / 8 % 40);
	for (i = 3; i < argc; i++)
		if (!strncmp(argv[i], "on=", 3)) { char file[MAX_PATH]; sprintf(file, "widgets/%s", argv[i] + 3); Save(file, "enabled", "1"); }
		else if (!strncmp(argv[i], "off=", 4)) { char file[MAX_PATH]; sprintf(file, "widgets/%s", argv[i] + 4); Save(file, "enabled", "0"); }
		else if (!strncmp(argv[i], "parts=", 6)) parts = atoi(argv[i] + 6);
		else if (!strncmp(argv[i], "scale=", 6)) scale = atof(argv[i] + 6);
		else if (!strncmp(argv[i], "menu=", 5)) s_menuSize = atoi(argv[i] + 5);
	{ const unsigned short single = 0x007F; __asm fldcw single }
	WgHostStart(&game);
	for (i = 0; i < frames; i++)
	{
		s_time = i / 60.0;
		s_frame = i;
		for (y = 0; y < H; y++)
			for (x = 0; x < W; x++)
				s_screen[y * W + x] = Ground(x, y);
		memset(s_told, 0, sizeof s_told);
		WgHostFrame(&s, W, H, scale, 10 + s_time, parts);
		if (i != frames / 2) continue;
		for (x = 3; x < argc; x++)
		{
			int mx, my;
			if (sscanf(argv[x], "down=%d,%d", &mx, &my) == 2)
			{
				printf("down %d,%d: %s\n", mx, my, WgHostMouse(WG_DOWN, mx, my, 0) ? "taken" : "passed on");
				WgHostMouse(WG_MOVE, mx + 50, my + 30, 0);
				WgHostMouse(WG_UP, mx + 50, my + 30, 0);
			}
			if (!strncmp(argv[x], "key=", 4)) printf("key %s: %s\n", argv[x] + 4, WgHostKey(1, argv[x] + 4, 0, 0, 0) ? "taken" : "passed on");
		}
	}
	__asm fnstcw cw
	{
		int told = 0, untold = 0, changed = 0;
		for (i = 0; i < W * H; i++)
		{
			const int differs = s_screen[i] != Ground(i % W, i / W);
			told += s_told[i];
			changed += differs;
			untold += differs && !s_told[i];
		}
		printf("touched %d changed %d untold %d late %d\n", told, changed, untold, s_late);
	}
	printf("fpu %04x\nparts %d\npresses %d\norders kept %d\n", cw, WgHostParts(), s_presses, s_kept);
	x = WgHostAreas(areas, 256);
	for (i = 0; i < x; i++) printf("area %d %d,%d %dx%d %d %s\n", areas[i].kind, areas[i].x, areas[i].y, areas[i].w, areas[i].h, areas[i].button, areas[i].name);
	for (i = 0; i < WgHostCount(); i++)
	{
		WgInfo info;
		WgHostInfo(i, &info);
		printf("widget %s state %d parts %d %.3f ms %u kB why %s\n", info.file, info.state, info.parts, info.milliseconds, (unsigned)(info.memory / 1024), info.why);
	}
	for (i = 0; i < s_savedCount; i++) printf("saved %s = %s\n", s_saved[i].key, s_saved[i].value);
	f = fopen(argv[3], "wb");
	fprintf(f, "P6 %d %d 255\n", W, H);
	for (i = 0; i < W * H; i++) fwrite(s_palette + s_screen[i] * 4, 1, 3, f);
	fclose(f);
	WgHostStop();
	WgDrawShutdown();
	return 0;
}
