#ifndef LUA_CORE_H
#define LUA_CORE_H
/* What every Lua state in the game needs, whoever hosts it: the widgets (../widgets/host.c) and the
   units' scripts (../units/host.c). Every guard on what a script may do is here and nowhere else, so
   that neither host can be without one the other has. In the DLL when either host is. */
#include <stddef.h>
#ifndef lua_h
typedef struct lua_State lua_State;             /* for the DLL's C++, which includes this without Lua's headers */
#endif

#define LC_SLICE 256                            /* instructions between two looks at a call's guards */
#define LC_MAX_C_STACK (128u << 10)             /* bytes of the processor's stack one call may take, of the game's 1 MB */
#define LC_MAX_LINES 200                        /* lines print writes in one call */
#define LC_SLOW_MS 1000                         /* a call into Lua, by the clock, that the host is told of */
#define LC_MAX_BLOCK (8u << 20)                 /* bytes of one text, or of one table's array (524288 values) or keys (262144) */

#ifdef __cplusplus
extern "C" {
#endif

#define LC __cdecl                              /* whatever the file that includes this is compiled as */

/* The game's simulation depends on how the processor rounds. Lua gets its own settings and the
   game gets its back, whatever Lua or a library it calls did to them. */
typedef struct LcFpu { unsigned short cw; unsigned mxcsr; } LcFpu;
void LC LcFpuEnter(LcFpu *f);
void LC LcFpuLeave(const LcFpu *f);

/* The guards of one Lua state and its coroutines. A host has one for each state it makes.

   Memory: an allocation that would pass the limit is refused, inside a protected call only (refused
   outside one, Lua would end the process). So is one block over LC_MAX_BLOCK: what a library
   function does to a text or a table in one instruction then takes a few milliseconds at most.
   Time: a call is ended as an error when it has run its count of instructions, if the host counts
   them. From then on every instruction is that error again, so no pcall of the script's own keeps it
   running. The count is the same on every machine, so a call ends at the same instruction on each,
   and in a recording played back. What one instruction does in C counts too, by its size: the texts
   it makes, compares or searches, the values table.insert moves, the pattern matcher's
   steps and table.sort's comparisons (the changes to the LuaJIT in ../3rdparty/luajit), so an
   instruction that works on megabytes is many instructions. The clock is not the same on every
   machine: a call that ran over LC_SLOW_MS by it, looked at every LC_SLICE instructions and when the
   outermost call returns, is only marked `slow` for the host to say so. A host whose scripts change
   nothing in the game sets `clockEnds` once it has its state: its calls then end there too, counted
   or not.
   Depth: the same when its functions call one another through C (string.gsub's function, a coroutine
   in a coroutine) until the processor's stack runs low: Lua counts its own stack and not that one,
   and the game dies when it is full.
   Lines: print is an error past LC_MAX_LINES in one call. */
enum { LC_OVER_COUNT = 1, LC_OVER_CLOCK, LC_OVER_DEPTH };
typedef struct LcGuard
{
	size_t memory, memoryLimit;                 /* the state's Lua memory, and the most it may take */
	const char *tooLong;                        /* the words of the error for time */
	int calls;                                  /* protected calls in progress */
	int refused;                                /* an allocation was: the host's to clear */
	const char *stack;                          /* the processor's stack where the outermost call began */
	int over;                                   /* LC_OVER_...: the call is being ended, or the last one was */
	int counted, slices;                        /* its instructions are; LC_SLICEs of them left */
	int inner, innerArmed;                      /* LC_SLICEs left to the calls made inside the outermost one,
	                                               together, once the first has started */
	int innerLines;                             /* lines they have written, together */
	unsigned long began;                        /* the outermost call, by the system's milliseconds */
	int slow;                                   /* it has run over LC_SLOW_MS by them */
	int clockEnds;                              /* the host's: a call that is slow is ended */
	int lines;                                  /* written in the call that runs: the outermost, or those inside it */
} LcGuard;

/* A state under `g`, which lives as long as it. NULL without memory. */
lua_State *LC LcNewState(LcGuard *g, size_t memoryLimit, const char *tooLong);
LcGuard *LC LcGuardOf(lua_State *L);

/* Around every protected call of the host's. `stack` is anything on the processor's stack where the
   outermost of them begins; it is not looked at for a call inside another on the same guard. */
void LC LcEnter(LcGuard *g, const void *stack);
void LC LcLeave(LcGuard *g);

/* Before each call into Lua: the count starts anew, `instructions` of it, or none counted for 0. The
   clock does not: it runs from the outermost call, whose `slow` it marks. Disarm when the outermost
   has returned.
   A call made from inside another (the game runs the new unit's Create at once inside self:Build and
   self:Become, 0x485DDD; its SET queues Activate, which still enters the host there) may
   run on one machine only, so it must not change the outer call's count: LcHold before it takes what
   the outer one has left, to the instruction, and LcResume after it gives that back. The calls made
   inside the outermost one share one count of `instructions` among them, so a loop that makes them
   is ended too, on the machine that makes them. The lines `print` writes are held the same way. */
void LC LcArm(lua_State *L, int instructions);
void LC LcDisarm(lua_State *L);
typedef struct LcHeld { int over, counted, slices, count, debt, lines; } LcHeld;
void LC LcHold(lua_State *L, LcHeld *held);
void LC LcResume(lua_State *L, const LcHeld *held);

/* print's line: the arguments as texts with a space between, left on the stack. An error past
   LC_MAX_LINES in one call, and for a tostring that gives no text. */
const char *LC LcLine(lua_State *L);

/* The libraries a script may use, without what could read a file, run bytecode or reach out of the
   state, and nothing compiled: the guards count instructions. xpcall is ours: its handler is called
   once the error is caught, not where it was raised. A script cannot tell the two apart, having no
   debug library, and a handler called where a guard's error is raised would run with the count off,
   for as long as it liked. In a protected call only: it can fail for memory. */
void LC LcOpenLibraries(lua_State *L);

/* Lua's own xpcall, for a host that wants an error's traceback from where it happened. */
void LC LcPushXpcall(lua_State *L);

/* Text only, never bytecode; the chunk is named so that messages say "scripts/x.lua:12". */
int LC LcLoadText(lua_State *L, const void *data, size_t size, const char *path);

/* A path inside the game's folder and its archives: none with a drive, a stream or a protocol (:),
   from a root or another machine (a leading \ or /), up a folder (..), or of a device (CON, COM1...).
   TA's reader would open any of them loose, and a network path gives the server the player's login. */
int LC LcInsideGame(const char *name);

/* A message handler: the error with where it came from. */
int LC LcTraceback(lua_State *L);

#ifdef __cplusplus
}
#endif
#endif
