/* In the DLL only with LUA_WIDGETS_ENABLE; host_test.py builds it alone, with WG_STANDALONE. */
#ifndef WG_STANDALONE
#include "../DDraw/config.h"
#endif
#if defined(WG_STANDALONE) || LUA_WIDGETS_ENABLE
#define _CRT_SECURE_NO_WARNINGS
#include <stdlib.h>
#include <string.h>
#include "menu.h"

static int Blank(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

/* Comments go first, inside values too. A block comment without an end takes the rest. */
static void DropComments(char *s, char *end)
{
	while (s + 1 < end)
	{
		if (s[0] == '/' && s[1] == '/')
			while (s < end && *s != '\n') *s++ = ' ';
		else if (s[0] == '/' && s[1] == '*')
		{
			*s++ = ' ';
			*s++ = ' ';
			while (s < end && !(s[0] == '*' && s + 1 < end && s[1] == '/')) *s++ = ' ';
			if (s < end) { *s++ = ' '; *s++ = ' '; }
		}
		else s++;
	}
}

/* [from, to) without the blanks around it, as a string in place. */
static char *Trim(char *from, char *to)
{
	while (from < to && Blank(*from)) from++;
	while (to > from && Blank(to[-1])) to--;
	*to = 0;
	return from;
}

int __cdecl WgReadGui(const void *text, size_t size, WgGadget *out, int max)
{
	enum { MOST = 1 << 20 };
	int depth = 0, count = 0, common = 0;       /* common: 1 in the gadget's first [COMMON], 2 after it */
	char *copy, *s, *end;
	if (!text || !size || size > MOST || !(copy = (char *)malloc(size + 1))) return -1;
	memcpy(copy, text, size);
	copy[size] = 0;
	end = copy + strlen(copy);
	DropComments(copy, end);
	for (s = copy;;)
	{
		while (s < end && Blank(*s)) s++;
		if (s == end) break;
		if (*s == '[')
		{
			char *close = (char *)memchr(s, ']', end - s), *name;
			if (!close) goto bad;
			name = Trim(s + 1, close);
			for (s = close + 1; s < end && Blank(*s); s++) {}
			if (s == end || *s != '{') goto bad;
			s++;
			if (depth == 0)
			{
				if (count < max) memset(&out[count], 0, sizeof out[count]);
				count++;
				common = 0;
			}
			else if (depth == 1 && !common && !_stricmp(name, "COMMON")) common = 1;
			depth++;
		}
		else if (*s == '}')
		{
			s++;
			if (!depth) break;                  /* TA stops reading here, without a word */
			if (--depth == 1 && common == 1) common = 2;
		}
		else
		{
			char *equals = (char *)memchr(s, '=', end - s), *stop, *key, *value;
			if (!equals || !(stop = (char *)memchr(equals, ';', end - equals))) goto bad;
			key = Trim(s, equals);
			value = Trim(equals + 1, stop);
			s = stop + 1;
			if (count > 0 && count <= max)
			{
				WgGadget *g = &out[count - 1];
				if (depth == 1 && !_stricmp(key, "grayedout")) g->grey = (unsigned char)(atoi(value) & 1);
				if (depth == 1 && !_stricmp(key, "quickkey")) g->key = (unsigned char)atoi(value);
				if (depth == 2 && common == 1)
				{
					if (!_stricmp(key, "id")) g->id = (unsigned char)atoi(value);
					else if (!_stricmp(key, "active")) g->active = (unsigned char)atoi(value);
					else if (!_stricmp(key, "commonattribs")) g->attribs = (unsigned char)atoi(value);
					else if (!_stricmp(key, "xpos")) g->x = (short)atoi(value);
					else if (!_stricmp(key, "ypos")) g->y = (short)atoi(value);
					else if (!_stricmp(key, "width")) g->w = (short)atoi(value);
					else if (!_stricmp(key, "height")) g->h = (short)atoi(value);
					else if (!_stricmp(key, "name"))
					{
						strncpy(g->name, value, 15);
						g->name[15] = 0;
					}
				}
			}
		}
	}
	if (depth) goto bad;
	free(copy);
	return count;
bad:
	free(copy);
	return -1;
}

#endif
