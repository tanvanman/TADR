#ifndef WIDGETS_HOST_H
#define WIDGETS_HOST_H
/* Loads the widget files, runs them and keeps what they draw. Plain C that knows nothing of the
   game: everything a widget can see or do goes through the WgGame functions the game fills in.
   The whole of it runs on the game's main thread, in game and never while a level loads. */
#include "draw.h"

#ifdef __cplusplus
extern "C" {
#endif

enum { WG_MINIMAP = 1, WG_SIDEPANEL = 2, WG_TOPBAR = 4, WG_BOTTOMBAR = 8, WG_ALLPARTS = 15 };

typedef struct WgResource { double stored, storage, income, use; } WgResource;

/* A player, and no more of them than the game would show. What a widget must not know is not here:
   seesEconomy 0 leaves metal and energy out. */
enum { WG_NOBODY, WG_ME, WG_ALLY, WG_ENEMY };
enum { WG_MAX_PLAYERS = 10 };
typedef struct WgPlayer
{
	int id;                                     /* 1.. */
	char name[32], side[32], prefix[8];         /* prefix: how the names of the side's art begin */
	unsigned color;                             /* 0xRRGGBB */
	int relation;                               /* WG_NOBODY: there is no "me" to relate to */
	int ai, alive, kills, losses;
	int notInGame;                              /* only owns units here: for TA.Player, not TA.Players */
	int seesEconomy, knowsRates;                /* knowsRates: income and use are known by now */
	WgResource metal, energy;
} WgPlayer;

typedef struct WgUnit
{
	int id, player;                             /* player: its owner's id */
	char name[32], title[32], owner[32];
	int mine, seesHealth, seesEconomy;          /* what the game would show of it */
	int health, maxHealth, kills;
	double metalMake, metalUse, energyMake, energyUse;
	char building[32];                          /* the type it is building, or "" */
	double buildDone;                           /* 0..1 of that */
} WgUnit;

typedef struct WgUnitInfo
{
	char name[32], title[32], description[64];
	double metal, energy, buildTime;
	int health;
	int mobile, builds, armed, makesMetal;      /* makesMetal: out of energy */
	int makes;                                  /* how many types it can build; -1: ask WgGame's builds */
	double metalMake, energyMake, extractsMetal, windPower, tidalPower, metalStorage, energyStorage;
	int radar, sonar, jammer;                   /* their reach */
	int sight, range;                           /* range: of the weapon that reaches farthest */
	int flies, hovers, water, cloaks;           /* water: it needs some to stand or swim in */
	double speed;                               /* map pixels a second */
	int footX, footY;                           /* map squares it stands on */
	char side[8];
} WgUnitInfo;

/* What stands on the map and is no unit: a wreck, a tree, a rock, a metal patch, a steam vent. */
typedef struct WgFeature
{
	char name[40], title[24];
	int reclaimable, hasValue;                  /* hasValue: the game shows its metal and energy */
	double metal, energy;
} WgFeature;

/* A button of the whole build menu, on any page: WG_MENU_ID + its unit type's number. */
enum { WG_MENU_ID = 0x10000 };
enum { WG_BUTTON_OTHER, WG_BUTTON_BUILD, WG_BUTTON_ORDER, WG_BUTTON_PAGE };
typedef struct WgButton
{
	int id;                                     /* its place in the panel, good while the panel stays */
	int kind, disabled, held, key;              /* key: the letter that presses it, or 0 */
	int x, y, w, h;                             /* in the panel, or on its page of the build menu */
	int page;                                   /* of the build menu, 0 for a button of the panel */
	int queued;                                 /* units queued on a build button */
	char name[20], text[64], help[128], unit[32];
} WgButton;

/* A value of the selected unit's menu, which its Lua script set (self:SetMenu). */
enum { WG_UNIT_MENU = 64 };
enum { WG_VALUE_FALSE, WG_VALUE_TRUE, WG_VALUE_NUMBER, WG_VALUE_TEXT };
typedef struct WgUnitValue { char name[32]; int is; double number; char text[33]; } WgUnitValue;

typedef struct WgPixels { const unsigned char *bits; int pitch, w, h; } WgPixels;

typedef struct WgRect { int x, y, w, h; } WgRect;

typedef struct WgGame
{
	void (WG *log)(const char *line);
	/* widgets\NAME.lua and the files they name, loose or in the mod's archives */
	void *(WG *read)(const char *path, size_t *size);
	void (WG *release)(void *data);
	/* A .GAF file as the game has it in memory, its offsets made pointers, or NULL if it has not, or
	   not yet. The block is the game's: asked for again before each drawing, and not kept. size: the
	   file's, also with NULL; 0 = no such file */
	const void *(WG *loadedGaf)(const char *path, size_t *size);
	void (WG *list)(void (WG *each)(void *context, const char *path), void *context);
	int (WG *load)(const char *widget, const char *key, char *out, size_t size);    /* 0 = never saved */
	void (WG *save)(const char *widget, const char *key, const char *value);

	double (WG *gameTime)(void);                /* seconds of play */
	int (WG *paused)(void);
	int (WG *resources)(WgResource *metal, WgResource *energy);
	int (WG *players)(WgPlayer *players, int max);                  /* without spectators; their number */
	int (WG *unitUnderMouse)(WgUnit *unit);
	int (WG *featureUnderMouse)(WgFeature *feature);
	int (WG *unitArea)(int id, WgRect *at);     /* the ground it stands on, on the screen or off it; 0: not to be seen */
	int (WG *selectedUnits)(WgUnit *units, int max);
	int (WG *unitInfo)(const char *name, WgUnitInfo *out);
	int (WG *infoCount)(void);
	int (WG *infoAt)(int i, WgUnitInfo *out);   /* 0 = nothing there */
	/* whether a builder's menu has the unit; NULL: how many it has. Reads the menu's files once */
	int (WG *builds)(const char *builder, const char *unit);
	/* the .GAF whose sprite of the type's name TA's own menu shows for it; 0: use unitPicture */
	int (WG *unitSprite)(const char *type, char *path, size_t size);
	WgImage *(WG *unitPicture)(const char *type);   /* freed by the host */
	int (WG *buttons)(WgButton *buttons, int max, char *panel, size_t panelSize);
	int (WG *buttonPixels)(int id, const char *name, WgPixels *pixels);
	void (WG *pressButton)(int id, const char *name, int right);    /* only ever under a real key or click */
	int (WG *hoveredButton)(char *name, size_t size);               /* its id, or 0 */
	int (WG *minimapPixels)(WgPixels *pixels);
	/* the megamap's picture, the map's proportions inside w by h screen pixels */
	int (WG *megamapPixels)(int w, int h, WgPixels *pixels);
	int (WG *cameraBox)(double *left, double *top, double *right, double *bottom);  /* 0..1 of the minimap */
	void (WG *mousePosition)(int *x, int *y);
	int (WG *originalArea)(int part, WgRect *at);                   /* 0: TA's own is not shown */
	/* every unit the selected builder can make, from all its pages. whole: the pages have nothing
	   else that the one TA shows does not have */
	int (WG *buildMenu)(WgButton *buttons, int max, int *whole);
	void (WG *pressMenu)(int id, int right);                        /* as pressButton */
	int (WG *hasOrders)(void);                                      /* TA's panel can stay on the orders */
	void (WG *keepOrders)(int on);                                  /* with every frame */
	/* the menu of the one selected unit, the player's own; how many values, 0 also when it has none */
	int (WG *unitMenu)(WgUnitValue *out, int max);
	int (WG *unitMenuPress)(const WgUnitValue *pressed);            /* only ever under a real key or click. 1: the unit's script is told */
} WgGame;

/* An area a widget has given to one of the game's own controls: the pointer there acts on the
   original, wherever that is. WG_AREA_COVER: nothing under it feels the pointer. */
enum { WG_AREA_COVER, WG_AREA_MINIMAP, WG_AREA_BUTTON };
typedef struct WgArea { int kind, x, y, w, h, button; char name[20]; } WgArea;

enum { WG_OFF, WG_WAITING, WG_RUNNING, WG_FAILED };
typedef struct WgInfo
{
	const char *file, *name, *description, *author, *why;   /* why: it failed or waits */
	int state, on, parts, runs;
	double milliseconds;                        /* of a frame, lately, in Lua and in drawing */
	size_t memory;
} WgInfo;

int WG WgHostStart(const WgGame *game);         /* finds and loads the widgets; their number */
void WG WgHostStop(void);
void WG WgHostReload(void);
/* One frame: Update, Draw where one is due, then what every widget last drew. allowed: the parts
   the player leaves to widgets; a widget that replaces any other waits. scale: screen pixels to
   one of the widgets' own. All the sizes and places they give and get are in theirs; everything
   else here is in screen pixels. */
void WG WgHostFrame(const WgSurface *s, int screenW, int screenH, double scale, double now, int allowed);
void WG WgHostDrawAgain(const WgSurface *s);    /* the same pictures once more, without Lua */
int WG WgHostParts(void);                       /* the parts widgets have taken over right now */
int WG WgHostAreas(WgArea *areas, int max);     /* the first is the lowest */
enum { WG_DOWN, WG_UP, WG_MOVE, WG_WHEEL };
int WG WgHostMouse(int what, int x, int y, int button);     /* 0 left 1 right 2 middle, or wheel notches; 1 = taken */
int WG WgHostKey(int down, const char *key, int shift, int ctrl, int alt);
int WG WgHostCount(void);
int WG WgHostInfo(int i, WgInfo *info);
void WG WgHostSwitch(int i, int on);

#ifdef __cplusplus
}
#endif
#endif
