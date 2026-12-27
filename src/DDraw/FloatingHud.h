#pragma once
#include "oddraw.h"
#include "CameraBounds.h"

struct _OFFSCREEN;

// The Minimalistic Left Sidebar: the battlefield fills the screen and TA's own HUD parts float
// over it, so nothing but the parts themselves takes space. Not the megamap.
//
// TA always puts the map 128 px from the left and 32 px from the top and bottom of its frame, and
// draws the HUD in that margin. With it on, a game runs on a frame 128 px wider and
// 64 px taller than the display mode, so the margin lies outside the screen and the map covers all
// of it. TA and every TADR overlay draw on that larger frame, a surface of our own standing in for
// the back buffer. Present crops it to the map and copies the shown parts (minimap, side panel,
// resource bar, unit info bar) out of the hidden margin onto the edges of the screen.
//
// The pointer goes the other way. A point on a copied part becomes the point it was copied from,
// so TA gets a real click on its real control; anywhere else it becomes the map point under it.
// Every reader gets it converted: the window messages, and TA's own GetCursorPos calls. Where TA
// moves the pointer itself (SetCursorPos), its point is turned back.
//
// Coordinates: "screen" is what the player sees, W x H. "Frame" is what TA and the overlays use,
// (W + 128) x (H + 64) while Active, and the same as the screen otherwise.
//
// Display only: the simulation never reads the frame's size, the camera or the pointer, and orders
// carry map positions. It is off until the mod's .ini has MinimalisticLeftSidebar = TRUE or the
// player turns it on; off, or below 800x600, a game keeps TA's classic layout. The player's choices
// are kept in hud.ini beside the exe. In a network game only the mod's .ini counts
// (HudSettings::Allowed): each player's own copy of it.
namespace FloatingHud
{
	enum Part { PART_MINIMAP, PART_PANEL, PART_TOPBAR, PART_BOTTOMBAR, PART_COUNT };
	// CHOICE_WIDGET: a Lua widget if one is ready for the part, TA's own otherwise.
	enum Choice { CHOICE_WIDGET, CHOICE_ORIGINAL, CHOICE_OFF };
	// TA's fixed margins around the map, which a larger frame hides; its side panel's top, under the minimap.
	const int MARGIN_LEFT = 128, MARGIN_TOP = 32, MARGIN_BOTTOM = 32;
	const int SIDE_PANEL_TOP = 128;

	void Install();                                 // from DllMain, before the game runs
	void Shutdown();                                // puts TA's own bytes back
	bool Active();                                  // this game's frame is larger than the display
	bool FrameIsLarger();                           // the same, also while the level still loads
	POINT Pointer();                                // in screen pixels
	bool FramePointer(POINT* p);                    // where TA has the pointer: on its frame
	// The screen pixel at which a point of TA's frame is drawn and can be clicked; false, p
	// untouched, where it is hidden or under something else.
	bool FrameToScreen(POINT* p);
	// The screen pixel of a point of the map, in map pixels, also off the screen; false while the
	// megamap covers the map.
	bool MapToScreen(int x, int y, int height, POINT* p);
	int DisplayWidth();
	int DisplayHeight();

	Choice GetChoice(Part part);
	void SetChoice(Part part, Choice choice);
	// Where TA's own part is on the screen; false while it is off or a widget has its place.
	bool PartArea(Part part, RECT* at);
	bool WantsMinimalSidebar();                     // from the next game on
	void SetWantsMinimalSidebar(bool on);
	bool CanFloat();                                // LUA_WIDGETS_ENABLE, and the exe is as expected

	// ---- for iddraw.cpp and iddrawsurface.cpp
	bool EnterMode(DWORD* width, DWORD* height);    // frame size in, display size out
	LPDIRECTDRAWSURFACE MakeFrame(LPDIRECTDRAW dd, LPDIRECTDRAWSURFACE realBack);
	LPDIRECTDRAWSURFACE RealBack();
	void ReleaseRealBack();
	// The end of a frame, after every overlay. Active: composes the real back buffer from the
	// frame. Otherwise: draws what goes over everything (the HUD settings) on the back buffer.
	void Present(LPDIRECTDRAWSURFACE back);
	// Every window message, first: widgets and the HUD settings may take it (true), and a mouse
	// position is turned from screen to frame.
	bool Message(HWND hwnd, UINT msg, WPARAM wParam, LPARAM* lParam);
	bool OwnsPointer();                             // TA's GetCursorPos calls come here

	// ---- for what draws or limits by position
	// Once a frame, before the GUI is drawn: which areas lie over the map, in screen pixels.
	void UpdateAreas();
	CameraBounds::Margins CameraMargins();
	// How far text at the left edge between these frame rows must move right, text at the top edge
	// down, and text at the bottom edge up, to clear the parts there.
	int TextInsetLeft(int top, int bottom);
	int TextInsetTop();
	int TextInsetBottom();
	// Both for text at the map's bottom left corner, some lines and more pixels high: its place, moved clear.
	void ClearBottomLeft(int* x, int* y, int lines = 1, int more = 0);
	void __stdcall DrawBps(_OFFSCREEN* surface);     // TA's +bps, moved the same way
	// Frame rectangle of the visible map; the whole surface outside a floating game.
	RECT VisibleFrame();
}
