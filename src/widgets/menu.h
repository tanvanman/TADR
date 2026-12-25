#ifndef WIDGETS_MENU_H
#define WIDGETS_MENU_H
/* Reads the gadgets of one .GUI file, as TA's own reader takes them (parser 0x4C2F60, gadgets
   0x4AEAC0): by position, one a top-level section, whatever the sections are called. A repeated
   [GADGET2] is a gadget of its own. Plain C that knows nothing of the game. */
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct WgGadget
{
	unsigned char id, active, attribs, grey;    /* bytes, as TA keeps them; all 0 without a [COMMON] */
	unsigned char key;                          /* quickkey: the character that presses it, or 0 */
	short x, y, w, h;
	char name[32];                              /* cut at 15 characters, as TA does */
} WgGadget;

/* The number of gadgets in the file, the first being its panel; at most max are written. -1: not
   a file TA would take. */
int __cdecl WgReadGui(const void *text, size_t size, WgGadget *out, int max);

#ifdef __cplusplus
}
#endif
#endif
