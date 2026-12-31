#pragma once
#include "oddraw.h"

typedef struct _OFFSCREEN OFFSCREEN;
struct WgSurface;

// HUD widgets written in Lua. The host that loads and runs them is src/widgets, which knows nothing
// of the game; this gives it the game: what a widget may see, the files, the keys and the mouse.
//
// A widget is a file widgets\NAME.lua, in the game's folder or one of its archives. Mods and
// players both add them, but in a network game only those in TA's archives run (any it loads, also
// one a player added), on or off as their own file says (HudSettings::Allowed). It can draw, and read
// what the player already sees of the game. It cannot act by itself: one real click or key of the
// player can press one thing. One of TA's buttons, or the minimap, gets the click itself; for an entry
// of the build menu HudBuildMenu::Press does what TA's own handler does, on any page. Widgets draw
// 8-bit pixels on TA's frame and run on its main thread between its HUD and its pointer, and the
// processor's rounding is restored after every call into Lua.
//
// All positions here are screen pixels (see FloatingHud.h).
namespace HudWidgets
{
	struct Area { RECT at, src; bool cover; };      // src: the control of TA's it stands for, on the frame
	struct Info
	{
		const char *name, *description, *why;
		bool on, running, failed;
		int parts;
		double milliseconds;
	};

	bool Available();                               // LUA_ENABLE, and not switched off for this game
	void Frame(OFFSCREEN* surface, bool floating);  // runs and draws them
	void DrawAgain(BYTE* bits, int pitch);          // the same pictures, on the same frame
	// WgSurface::touch for a surface the game's picture is on. The hardware renderer draws the units after
	// that picture: it leaves out what it is told of here.
	int __cdecl Touch(const WgSurface* s, int x, int y, int w, int h, int how);
	void GameEnded();
	bool Running();
	int Parts();                                    // 1 << FloatingHud::Part, taken over right now
	int PartsOffered();                             // and those a widget that is on could take
	int Areas(Area* areas, int max);                // the first is the lowest
	// fresh: nothing of the game's lies over the widgets at this point
	bool Mouse(UINT msg, WPARAM wParam, int x, int y, bool fresh);
	bool Key(UINT msg, WPARAM wParam);

	int Count();
	bool GetInfo(int i, Info* info);
	void Switch(int i, bool on);
	// The widgets grow with the screen: pixels to one of theirs. 1 up to 1080 rows, then as many
	// times as the screen is higher.
	double ScreenScale(int width, int height);
	// The same times the player's own percentage, as far as the parts still fit side by side.
	double Scale(int width, int height);
	double LargestScale(int width, int height);
	enum { SIZE_LEAST = 50, SIZE_MOST = 200, SIZE_STEP = 10 };
	int Size();                                     // per cent, kept in hud.ini; 100 in a network game
	void SetSize(int percent);
	void Reload();
}
