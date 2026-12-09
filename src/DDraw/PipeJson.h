#pragma once

#ifdef TADR_DEBUG_PIPE

// What the driving commands share: the reply they build, the frame they describe, and the log.
// A reply is one line on the pipe, so nothing written here may hold a newline.

#include <windows.h>
#include <stdarg.h>
#include <stdio.h>
#include <string>

typedef std::string JOUT;

inline void jp(JOUT* o, const char* fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	int n = _vscprintf(fmt, ap);
	va_end(ap);
	if (n <= 0)
		return;
	size_t at = o->size();
	o->resize(at + (size_t)n + 1);
	va_start(ap, fmt);
	vsnprintf(&(*o)[at], (size_t)n + 1, fmt, ap);
	va_end(ap);
	o->resize(at + (size_t)n);
}

inline void jc(JOUT* o, char c)
{
	o->push_back(c);
}

// The screen the commands describe: TA's logical screen (main+0x37E1F/+0x37E23), which is also
// the game window's client area -- TADR draws 1:1 -- and a count of the frames the pipe has seen.
struct PipeFrame
{
	unsigned frame_counter;
	int game_width, game_height;
	int vp_x, vp_y, vp_w, vp_h;
};
typedef PipeFrame TAGPU_FRAME;

// True on TA's own thread at the in-play frame callback (GameTickHook): the only place a walk of
// the unit array is made, because the loader thread builds it while a level loads.
bool PipeInPlay();

// The frame as it is now: the logical screen and the pipe's frame count.
PipeFrame PipeCurrentFrame();

void PipeLog(const char* line);

void PipeGuiSnapshot(const PipeFrame* f, JOUT* out);
void PipeCatalogueUnits(const PipeFrame* f, JOUT* reply);
void PipeCatalogueFeatures(const PipeFrame* f, JOUT* reply);

#endif // TADR_DEBUG_PIPE
