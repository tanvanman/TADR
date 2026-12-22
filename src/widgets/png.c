/* In the DLL only with LUA_WIDGETS_ENABLE; host_test.py builds it alone, with WG_STANDALONE. */
#ifndef WG_STANDALONE
#include "../DDraw/config.h"
#endif
#if defined(WG_STANDALONE) || LUA_WIDGETS_ENABLE
/* A small PNG reader: 8-bit grey, grey+alpha, RGB, RGBA and palette images, not interlaced, which
   is what image editors save. The files come from players and mods, so every length is checked. */
#include <stdlib.h>
#include <string.h>
#include "draw.h"

typedef struct Bits
{
	const unsigned char *at, *end;
	unsigned held;
	int count;
	int bad;
} Bits;

static unsigned Get(Bits *b, int n)
{
	unsigned v;
	while (b->count < n)
	{
		if (b->at >= b->end) { b->bad = 1; return 0; }
		b->held |= (unsigned)*b->at++ << b->count;
		b->count += 8;
	}
	v = b->held & ((1u << n) - 1);
	b->held >>= n;
	b->count -= n;
	return v;
}

typedef struct Huff { unsigned short count[16], symbol[288]; } Huff;

static int Build(Huff *h, const unsigned char *lengths, int n)
{
	unsigned short offs[16];
	int i, left = 1;
	memset(h->count, 0, sizeof h->count);
	for (i = 0; i < n; i++) h->count[lengths[i]]++;
	for (i = 1; i < 16; i++)
	{
		left = left * 2 - h->count[i];
		if (left < 0) return 0;                 /* more codes than fit */
	}
	offs[1] = 0;
	for (i = 1; i < 15; i++) offs[i + 1] = (unsigned short)(offs[i] + h->count[i]);
	for (i = 0; i < n; i++)
		if (lengths[i]) h->symbol[offs[lengths[i]]++] = (unsigned short)i;
	h->count[0] = 0;
	return 1;
}

static int Symbol(Bits *b, const Huff *h)
{
	int code = 0, first = 0, index = 0, len;
	for (len = 1; len < 16; len++)
	{
		const int count = h->count[len];
		code |= (int)Get(b, 1);
		if (b->bad) return -1;
		if (code - count < first) return h->symbol[index + (code - first)];
		index += count;
		first = (first + count) << 1;
		code <<= 1;
	}
	b->bad = 1;
	return -1;
}

static int Inflate(const unsigned char *in, size_t inSize, unsigned char *out, size_t outSize)
{
	static const unsigned short lenBase[] = { 3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258 };
	static const unsigned char lenExtra[] = { 0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0 };
	static const unsigned short distBase[] = { 1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577 };
	static const unsigned char distExtra[] = { 0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13 };
	static const unsigned char order[] = { 16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15 };
	Bits b;
	size_t n = 0;
	int last;
	memset(&b, 0, sizeof b);
	b.at = in;
	b.end = in + inSize;
	do
	{
		int type;
		Huff lit, dist;
		last = (int)Get(&b, 1);
		type = (int)Get(&b, 2);
		if (b.bad) return 0;
		if (type == 0)
		{
			unsigned len, inv;
			b.held = 0;
			b.count = 0;
			if (b.end - b.at < 4) return 0;
			len = b.at[0] | b.at[1] << 8;
			inv = b.at[2] | b.at[3] << 8;
			b.at += 4;
			if ((len ^ 0xFFFF) != inv || (size_t)(b.end - b.at) < len || outSize - n < len) return 0;
			memcpy(out + n, b.at, len);
			b.at += len;
			n += len;
			continue;
		}
		if (type == 3) return 0;
		{
			unsigned char lengths[320];
			int i;
			if (type == 1)
			{
				for (i = 0; i < 144; i++) lengths[i] = 8;
				for (; i < 256; i++) lengths[i] = 9;
				for (; i < 280; i++) lengths[i] = 7;
				for (; i < 288; i++) lengths[i] = 8;
				if (!Build(&lit, lengths, 288)) return 0;
				for (i = 0; i < 30; i++) lengths[i] = 5;
				if (!Build(&dist, lengths, 30)) return 0;
			}
			else
			{
				const int nlit = (int)Get(&b, 5) + 257, ndist = (int)Get(&b, 5) + 1, ncode = (int)Get(&b, 4) + 4;
				Huff code;
				if (b.bad || nlit > 286 || ndist > 30) return 0;
				memset(lengths, 0, sizeof lengths);
				for (i = 0; i < ncode; i++) lengths[order[i]] = (unsigned char)Get(&b, 3);
				if (b.bad || !Build(&code, lengths, 19)) return 0;
				memset(lengths, 0, sizeof lengths);
				for (i = 0; i < nlit + ndist;)
				{
					int sym = Symbol(&b, &code), prev = 0, rep;
					if (sym < 0) return 0;
					if (sym < 16) { lengths[i++] = (unsigned char)sym; continue; }
					if (sym == 16)
					{
						if (i == 0) return 0;
						prev = lengths[i - 1];
						rep = 3 + (int)Get(&b, 2);
					}
					else rep = sym == 17 ? 3 + (int)Get(&b, 3) : 11 + (int)Get(&b, 7);
					if (b.bad || i + rep > nlit + ndist) return 0;
					while (rep--) lengths[i++] = (unsigned char)prev;
				}
				if (!Build(&lit, lengths, nlit) || !Build(&dist, lengths + nlit, ndist)) return 0;
			}
		}
		for (;;)
		{
			int sym = Symbol(&b, &lit);
			if (sym < 0) return 0;
			if (sym < 256)
			{
				if (n >= outSize) return 0;
				out[n++] = (unsigned char)sym;
			}
			else if (sym == 256) break;
			else
			{
				size_t len, d;
				sym -= 257;
				if (sym >= 29) return 0;
				len = lenBase[sym] + Get(&b, lenExtra[sym]);
				sym = Symbol(&b, &dist);
				if (sym < 0 || sym >= 30) return 0;
				d = distBase[sym] + Get(&b, distExtra[sym]);
				if (b.bad || d > n || outSize - n < len) return 0;
				while (len--) { out[n] = out[n - d]; n++; }
			}
		}
	} while (!last);
	return n == outSize;
}

static unsigned Be32(const unsigned char *p) { return (unsigned)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }

static int Paeth(int a, int b, int c)
{
	const int p = a + b - c, pa = abs(p - a), pb = abs(p - b), pc = abs(p - c);
	return pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
}

unsigned char *WG WgDecodePng(const unsigned char *data, size_t size, int *outW, int *outH, const char **why)
{
	static const unsigned char magic[8] = { 0x89, 'P', 'N', 'G', 13, 10, 26, 10 };
	const char *bad = "not a PNG file, or a damaged one";
	unsigned char pal[256][4], *idat = NULL, *raw = NULL, *rgba = NULL;
	size_t at = 8, idatSize = 0, stride;
	int w = 0, h = 0, type = -1, channels = 0, x, y;

	memset(pal, 255, sizeof pal);
	if (size < 33 || memcmp(data, magic, 8)) goto fail;
	while (size - at >= 12)
	{
		const size_t len = Be32(data + at);
		const unsigned char *id = data + at + 4, *body = id + 4;
		if (len > size - at - 12) goto fail;
		if (!memcmp(id, "IHDR", 4))
		{
			if (len < 13) goto fail;
			w = (int)Be32(body);
			h = (int)Be32(body + 4);
			type = body[9];
			if (w < 1 || h < 1 || w > 4096 || h > 4096) { bad = "a PNG may be 1 to 4096 pixels a side"; goto fail; }
			if (body[8] != 8) { bad = "only PNG files with 8 bits a channel can be read"; goto fail; }
			if (body[12]) { bad = "interlaced PNG files cannot be read"; goto fail; }
			channels = type == 0 ? 1 : type == 2 ? 3 : type == 3 ? 1 : type == 4 ? 2 : type == 6 ? 4 : 0;
			if (!channels) goto fail;
		}
		else if (!memcmp(id, "PLTE", 4))
		{
			size_t i;
			for (i = 0; i < len / 3 && i < 256; i++) memcpy(pal[i], body + i * 3, 3);
		}
		else if (!memcmp(id, "tRNS", 4) && type == 3)
		{
			size_t i;
			for (i = 0; i < len && i < 256; i++) pal[i][3] = body[i];
		}
		else if (!memcmp(id, "IDAT", 4))
		{
			unsigned char *more = (unsigned char *)realloc(idat, idatSize + len + 1);
			if (!more) goto fail;
			idat = more;
			memcpy(idat + idatSize, body, len);
			idatSize += len;
		}
		else if (!memcmp(id, "IEND", 4)) break;
		at += len + 12;
	}
	if (!channels || idatSize < 6) goto fail;
	stride = (size_t)w * channels;
	raw = (unsigned char *)malloc((stride + 1) * h);
	rgba = (unsigned char *)malloc((size_t)w * h * 4);
	if (!raw || !rgba) { bad = "out of memory"; goto fail; }
	if (!Inflate(idat + 2, idatSize - 2, raw, (stride + 1) * h)) goto fail;
	for (y = 0; y < h; y++)
	{
		unsigned char *row = raw + (stride + 1) * y + 1, *up = y ? row - stride - 1 : NULL, *to = rgba + (size_t)w * y * 4;
		const int filter = row[-1];
		size_t i;
		if (filter > 4) goto fail;
		for (i = 0; filter && i < stride; i++)
		{
			const int a = i >= (size_t)channels ? row[i - channels] : 0, b = up ? up[i] : 0,
				c = up && i >= (size_t)channels ? up[i - channels] : 0;
			row[i] = (unsigned char)(row[i] + (filter == 1 ? a : filter == 2 ? b : filter == 3 ? (a + b) / 2 : Paeth(a, b, c)));
		}
		for (x = 0; x < w; x++, to += 4, row += channels)
			switch (type)
			{
			case 0: to[0] = to[1] = to[2] = row[0]; to[3] = 255; break;
			case 2: memcpy(to, row, 3); to[3] = 255; break;
			case 3: memcpy(to, pal[row[0]], 4); break;
			case 4: to[0] = to[1] = to[2] = row[0]; to[3] = row[1]; break;
			default: memcpy(to, row, 4);
			}
	}
	free(idat);
	free(raw);
	*outW = w;
	*outH = h;
	return rgba;
fail:
	free(idat);
	free(raw);
	free(rgba);
	if (why) *why = bad;
	return NULL;
}

#endif
