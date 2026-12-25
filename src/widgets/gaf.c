/* In the DLL only with LUA_WIDGETS_ENABLE; host_test.py builds it alone, with WG_STANDALONE. */
#ifndef WG_STANDALONE
#include "../DDraw/config.h"
#endif
#if defined(WG_STANDALONE) || LUA_WIDGETS_ENABLE
#define _CRT_SECURE_NO_WARNINGS
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "gaf.h"

enum { LARGEST = 32767 };                       /* a side of a frame */

typedef struct Head { int w, h, x, y, clear, packed, layers; size_t at; } Head;

static int Fits(const WgGaf *f, size_t at, size_t len) { return f->data && at <= f->size && f->size - at >= len; }
static unsigned U8(const WgGaf *f, size_t at) { return ((const unsigned char *)f->data)[at]; }
static unsigned U16(const WgGaf *f, size_t at) { return U8(f, at) | U8(f, at + 1) << 8; }
static unsigned U32(const WgGaf *f, size_t at) { return U16(f, at) | U16(f, at + 2) << 16; }
static size_t Place(const WgGaf *f, size_t at) { return U32(f, at) - f->base; }     /* an offset again */

static int ReadHead(const WgGaf *f, size_t at, Head *h)
{
	if (!Fits(f, at, 24)) return 0;
	h->w = (int)U16(f, at);
	h->h = (int)U16(f, at + 2);
	h->x = (short)U16(f, at + 4);
	h->y = (short)U16(f, at + 6);
	h->clear = (int)U8(f, at + 8);
	h->packed = (int)U8(f, at + 9);
	h->layers = (int)U8(f, at + 10);
	h->at = Place(f, at + 16);
	return h->w <= LARGEST && h->h <= LARGEST;
}

/* Whether all of a layer is in the block. */
static int Whole(const WgGaf *f, const Head *h)
{
	size_t at = h->at;
	int y;
	if (!h->packed) return Fits(f, at, (size_t)h->w * h->h);
	for (y = 0; y < h->h; y++)
	{
		if (!Fits(f, at, 2) || !Fits(f, at + 2, U16(f, at))) return 0;
		at += 2 + U16(f, at);
	}
	return 1;
}

/* The layer i of a frame, which is the frame itself when it has none. TA's loader takes one level. */
static int ReadLayer(const WgGaf *f, const Head *h, int i, Head *layer)
{
	if (!h->layers) *layer = *h;
	else if (!Fits(f, h->at, h->layers * 4) || !ReadHead(f, Place(f, h->at + i * 4), layer) || layer->layers) return 0;
	return Whole(f, layer);
}

static void Put(const WgGafFrame *to, unsigned char *out, int x, int y, unsigned value, int clear)
{
	if ((int)value == clear || x < 0 || y < 0 || x >= to->w || y >= to->h) return;
	out[(size_t)y * to->w + x] = (unsigned char)value;
	out[(size_t)to->w * to->h + (size_t)y * to->w + x] = 255;
}

/* A layer that is Whole, its own point on the frame's. */
static void AddLayer(const WgGaf *f, const Head *h, const WgGafFrame *to, unsigned char *out)
{
	const int left = to->x - h->x, top = to->y - h->y;
	size_t at = h->at;
	int x, y;
	for (y = 0; y < h->h; y++)
	{
		size_t end;
		if (!h->packed)
		{
			for (x = 0; x < h->w; x++) Put(to, out, left + x, top + y, U8(f, at++), h->clear);
			continue;
		}
		end = at + 2 + U16(f, at);
		for (at += 2, x = 0; at < end && x < h->w;)
		{
			const int code = (int)U8(f, at++);
			int run = (code >> 2) + 1;
			if (code & 1) x += code >> 1;
			else if (code & 2)
			{
				if (at >= end) break;
				for (; run--; x++) if (x < h->w) Put(to, out, left + x, top + y, U8(f, at), h->clear);
				at++;
			}
			else
				for (; run-- && at < end; x++, at++) if (x < h->w) Put(to, out, left + x, top + y, U8(f, at), h->clear);
		}
		at = end;
	}
}

static int ReadFrame(const WgGaf *f, size_t at, WgGafFrame *out)
{
	Head h, layer;
	int i;
	if (!ReadHead(f, at, &h)) return 0;
	for (i = 0; i < (h.layers ? h.layers : 1); i++)
		if (!ReadLayer(f, &h, i, &layer)) return 0;
	out->w = h.w ? h.w : 1;                     /* fonts have empty ones */
	out->h = h.h ? h.h : 1;
	out->x = h.x;
	out->y = h.y;
	out->at = at;
	return 1;
}

int __cdecl WgGafPixels(const WgGaf *f, const WgGafFrame *frame, unsigned char *out)
{
	Head h, layer;
	int i;
	memset(out, 0, (size_t)frame->w * frame->h * 2);
	if (!ReadHead(f, frame->at, &h)) return 0;
	for (i = 0; i < (h.layers ? h.layers : 1); i++)
	{
		if (!ReadLayer(f, &h, i, &layer)) return 0;
		AddLayer(f, &layer, frame, out);
	}
	return 1;
}

const unsigned char *__cdecl WgGafRaw(const WgGaf *f, const WgGafFrame *frame, int *clear)
{
	Head h;
	if (!ReadHead(f, frame->at, &h) || h.layers || h.packed || h.w != frame->w || h.h != frame->h || !Whole(f, &h)) return NULL;
	*clear = h.clear;
	return (const unsigned char *)f->data + h.at;
}

int __cdecl WgGafFrames(const WgGaf *f, const char *name, WgGafFrame **frames, const char **why)
{
	static char names[300];
	size_t i, count, found = 0;
	int n, k;
	*frames = NULL;
	*why = "not a GAF file, or a damaged one";
	if (!Fits(f, 0, 12)) return 0;
	count = U32(f, 4);
	if (count > f->size / 4 || !Fits(f, 12, count * 4)) return 0;
	strcpy(names, "it has no sprite of that name, but ");
	for (i = 0; i < count && !found; i++)
	{
		const size_t at = Place(f, 12 + i * 4);
		char own[33];
		if (!Fits(f, at, 40)) continue;         /* one mod has a file with a bad one */
		memcpy(own, (const char *)f->data + at + 8, 32);
		own[32] = 0;
		if (!_stricmp(own, name) || (!*name && count == 1)) found = at;
		else if (strlen(names) < sizeof names - 40) sprintf(names + strlen(names), "%s%s", i ? ", " : "", own);
		else if (names[strlen(names) - 1] != '.') strcat(names, "...");
	}
	if (!found)
	{
		*why = !count ? "there is nothing in it" : *name ? names : "say which of its sprites: \"file.gaf:NAME\"";
		return 0;
	}
	n = (int)U16(f, found);
	if (!n || !Fits(f, found + 40, n * 8) || !(*frames = (WgGafFrame *)calloc(n, sizeof **frames))) return 0;
	for (k = 0; k < n; k++)
	{
		if (!ReadFrame(f, Place(f, found + 40 + k * 8), &(*frames)[k]))
		{
			free(*frames);
			*frames = NULL;
			return 0;
		}
		(*frames)[k].ticks = (int)U16(f, found + 44 + k * 8);
	}
	return n;
}

#endif
