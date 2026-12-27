#ifndef WIDGETS_GAF_H
#define WIDGETS_GAF_H
/* Reads the sprites of a .GAF file, either as it is on disk or as TA keeps it in memory, where its
   loader (0x4B8C60) has made pointers of the offsets and changed nothing else. No byte outside the
   block is ever read, whatever is in it. Plain C that knows nothing of the game. */
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct WgGaf
{
	const void *data;                           /* NULL: not there now */
	size_t size;
	unsigned base;                              /* what TA added to the offsets: the block's address. 0: a file */
} WgGaf;

typedef struct WgGafFrame
{
	int w, h;                                   /* at least 1 x 1 */
	int x, y;                                   /* the point of it that TA puts where it draws */
	int ticks;                                  /* how long it shows in an animation, 30 to a second (0x4B8BF0) */
	size_t at;                                  /* its place in the file */
} WgGafFrame;

/* The frames of the sprite of that name, the first of it in the file, any case; an empty name is for
   a file with only one. How many there are; 0 = none, with a reason in *why, good until the next
   call. free() *frames. */
int __cdecl WgGafFrames(const WgGaf *gaf, const char *name, WgGafFrame **frames, const char **why);

/* The pixels of one, its layers put together as TA's own blit does (0x4B7F90): w * h colour numbers,
   then w * h of 255 drawn or 0 not. 0: they are not there or damaged. */
int __cdecl WgGafPixels(const WgGaf *gaf, const WgGafFrame *frame, unsigned char *out);

/* The same in place, w * h colour numbers of which *clear is not drawn. NULL: only WgGafPixels can. */
const unsigned char *__cdecl WgGafRaw(const WgGaf *gaf, const WgGafFrame *frame, int *clear);

#ifdef __cplusplus
}
#endif
#endif
