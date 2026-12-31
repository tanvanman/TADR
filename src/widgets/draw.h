#ifndef WIDGETS_DRAW_H
#define WIDGETS_DRAW_H
/* 8-bit software drawing for the widgets: boxes, lines, text and pictures, with see-through
   colours matched to the palette. Plain C that knows nothing of the game it draws in: the game
   gives it a surface and the 256 colours. One thread only. */
#include <stddef.h>
#include "gaf.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The DLL around this is built with /Gz and Lua with /Gd, so every call between them says which. */
#define WG __cdecl

typedef unsigned int WgColor;                   /* 0xAARRGGBB, alpha 255 = opaque */

typedef struct WgSurface
{
	unsigned char *bits;
	int pitch;
	int left, top, right, bottom;               /* nothing is drawn outside this, in surface pixels */
	int ox, oy;                                 /* where drawing's (0, 0) is on the surface */
	/* NULL, or told of every place in surface pixels right before it is drawn on. WG_LOOK only asks: 0 =
	   the place is of no interest to it. The others may leave out holes, or not, as is cheaper. */
	int (WG *touch)(const struct WgSurface *s, int x, int y, int w, int h, int how);
} WgSurface;
enum { WG_LOOK, WG_COVER, WG_MIX };             /* touch: nothing of what was there is left, or may show through */

void WG WgSetPalette(const unsigned char *rgbx);   /* 256 x {r, g, b, unused}; cheap when unchanged */
unsigned char WG WgNearest(int r, int g, int b);

void WG WgBox(const WgSurface *s, int x, int y, int w, int h, WgColor c);
void WG WgFrame(const WgSurface *s, int x, int y, int w, int h, int thick, WgColor c);
void WG WgLine(const WgSurface *s, int x1, int y1, int x2, int y2, WgColor c);
void WG WgCircle(const WgSurface *s, int x, int y, int radius, int thick, WgColor c);    /* thick 0: filled */

/* How a picture, or a text in one of TA's fonts, is resized: enlarge | shrink << 4, of
   each side on its own. 0: WG_SMOOTH and WG_AREA.
   WG_NEAREST: one pixel of the source, its colour as it is. WG_SMOOTH: two to blend, around the place.
   WG_AREA: all the source that the pixel covers; enlarged, that is sharp squares, even at any size. */
enum { WG_NEAREST = 1, WG_SMOOTH, WG_AREA };

/* ---- text. A face is a system font's name, or the name WgAddFont or WgAddFnt gave. */
typedef struct WgTextStyle
{
	const char *face;                           /* NULL: the default face */
	int size;                                   /* height of a line, pixels */
	int bold;
	int align;                                  /* 0 left, 1 centre, 2 right: what x is */
	int shadow;
	WgColor color;
	int how;                                    /* one of TA's fonts is resized; nothing for the others */
} WgTextStyle;
void WG WgText(const WgSurface *s, const char *utf8, int x, int y, const WgTextStyle *style);
void WG WgMeasureText(const char *utf8, const WgTextStyle *style, int *w, int *h);
/* Registers a TTF/OTF file's bytes for this process; face gets its name. 0 = not a font. */
int WG WgAddFont(const void *data, size_t size, char *face, size_t faceSize);
/* The same for one of TA's own .FNT files. Returns the height of its letters, which at that size are
   drawn pixel for pixel. It has no bold. */
int WG WgAddFnt(const void *data, size_t size, char *face, size_t faceSize);

/* ---- pictures */
typedef struct WgImage WgImage;
WgImage *WG WgImageFromPng(const void *data, size_t size, const char **why);
/* PCX, 8 bits: gamePalette = its pixels are the game's own colour numbers */
WgImage *WG WgImageFromPcx(const void *data, size_t size, int gamePalette, const char **why);
/* One sprite of a .GAF file. Its pixels stay there and are read with each new drawing, so gaf has to
   live as long as the image. While its data is NULL only what was drawn before can be drawn. */
WgImage *WG WgImageFromGaf(const WgGaf *gaf, const char *name, const char **why);
void WG WgImageFree(WgImage *image);
int WG WgImageFrames(const WgImage *image);        /* 1 for all but a sprite */
WgImage *WG WgImageFrame(WgImage *image, int n);   /* from 0; it lives as long as the image */
/* The frame that an animation shows after so many seconds, -1 when it is over. */
int WG WgImageFrameAt(const WgImage *image, double seconds, int loop);
void WG WgImageSize(const WgImage *image, int *w, int *h);
void WG WgImagePoint(const WgImage *image, int *x, int *y);   /* what TA puts where it draws a sprite */
size_t WG WgImageMemory(const WgImage *image);
/* part: left, top, width and height of what is drawn of the picture, NULL for all of it. Nothing
   beside it shows at the edges. */
void WG WgDrawImage(const WgSurface *s, WgImage *image, const int *part, int x, int y, int w, int h, int alpha, int how);
/* The picture cut in nine: its corners keep their shape, the edges and the middle stretch to fill w x h
   or, with tile, repeat. border: left, top, right, bottom, in pixels of the picture. scale: screen
   pixels to one of those, for the corners, the borders and the tiles. */
void WG WgDrawPanel(const WgSurface *s, WgImage *image, const int *part, int x, int y, int w, int h, const short border[4],
	double scale, int tile, int alpha, int how);
/* Pixels that change while the game runs, already in the game's colours. The second one
   resizes them as how says (the result is kept until the pixels change, in the slot given); the
   first is WG_NEAREST. */
void WG WgDrawPixels(const WgSurface *s, const unsigned char *pixels, int pitch, int sw, int sh,
	int x, int y, int w, int h);
typedef struct WgScaled WgScaled;
WgScaled *WG WgScaledNew(void);
void WG WgScaledFree(WgScaled *scaled);
void WG WgDrawPixelsSmooth(const WgSurface *s, WgScaled *keep, const unsigned char *pixels, int pitch,
	int sw, int sh, int x, int y, int w, int h, int how);

void WG WgDrawShutdown(void);

/* png.c: 8-bit RGBA out, freed with free(); NULL with a reason in *why */
unsigned char *WG WgDecodePng(const unsigned char *data, size_t size, int *w, int *h, const char **why);

#ifdef __cplusplus
}
#endif
#endif
