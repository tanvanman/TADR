#include "FloatingHud.h"
#include "PipeDriving.h"

#ifdef TADR_DEBUG_PIPE

#include "PipeJson.h"
#include "PipeScenario.h"
#include "ScriptTrace.h"
#include "DebugPipeServer.h"
#include "GameTickHook.h"
#include "iddrawsurface.h"
#include "tamem.h"
#include "tafunctions.h"
#include "CameraBounds.h"
#include "ExtraWeapons.h"
#include "WeaponFiredExt.h"

#include <windows.h>
#include <sstream>
#include <vector>

// Engine addresses. Every one is the same in the retail 3.1 exe and the 3.9.02 exe TADR runs on
// (a whole-image compare differs at six code sites, none of these).
static const unsigned ST_ALIVE = 0x10000000;   // UnitStruct.UnitSelected: the slot holds a live unit
// The input rings are TAProgramStruct's (tamem.h): the window procedure 0x4B5CC0 pushes, the frame
// pops. These bound the capacities read back, which are engine data until checked.
static const int MR_MAXCAP = 4096, KR_MAXCAP = 30;

static TAdynmemStruct* Main()
{
	return *TAmainStruct_PtrPtr;
}

// Committed and readable: a pointer taken out of engine memory is a value until this says so.
static bool Readable(const void* p, size_t n)
{
	MEMORY_BASIC_INFORMATION mbi;
	const char* c = (const char*)p;
	if (!p)
		return false;
	while (n)
	{
		if (!VirtualQuery(c, &mbi, sizeof mbi) || mbi.State != MEM_COMMIT || (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)))
			return false;
		size_t span = (size_t)((const char*)mbi.BaseAddress + mbi.RegionSize - c);
		if (span >= n)
			return true;
		n -= span;
		c += span;
	}
	return true;
}

static bool Writable(const void* p, size_t n)
{
	MEMORY_BASIC_INFORMATION mbi;
	if (!Readable(p, n) || !VirtualQuery(p, &mbi, sizeof mbi))
		return false;
	const DWORD w = PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
	return (mbi.Protect & w) != 0 && (size_t)((const char*)mbi.BaseAddress + mbi.RegionSize - (const char*)p) >= n;
}

void PipeLog(const char* line)
{
	IDDrawSurface::OutptFmtTxt("[DebugPipe] %s", line);
}

// ------------------------------------------------------------------------------------- state

static UINT s_wakeMsg, s_injectMsg;
static volatile LONG s_shield;          // hardware input blocked, polls answered from the state below
static unsigned s_frames;               // presents (Unlock) on TA's thread
static volatile LONG s_wakePending;     // a wake message is in TA's queue
static __declspec(thread) bool s_inPlay; // inside a Tick drain

// The virtual input state the injected events make, which TA's polls read while the shield is
// on. Written on TA's thread, except s_async's pressed-since-the-last-poll byte, which a
// GetAsyncKeyState poll clears on whichever thread polls; the polls read it from any thread. Every
// field is a byte or one packed LONG, so nothing tears.
static volatile unsigned char s_down[256], s_toggle[256], s_async[256];
static volatile LONG s_cursor;          // (y << 16) | x, client pixels
static volatile LONG s_cursorSet;       // an injected mouse event has placed it

bool PipeInPlay()
{
	return s_inPlay;
}

static PipeFrame Frame();

PipeFrame PipeCurrentFrame()
{
	return Frame();
}

HWND PipeDriving::GameWindow()
{
	TAProgramStruct* prog = TAProgramStruct_PtrPtr ? *TAProgramStruct_PtrPtr : NULL;
	return prog ? prog->TAClass_Hwnd : NULL;
}

bool PipeDriving::OnGameThread()
{
	HWND hwnd = GameWindow();
	return hwnd && GetWindowThreadProcessId(hwnd, NULL) == GetCurrentThreadId();
}

void PipeDriving::Wake()
{   // one wake in TA's queue at a time: a thread blocked for minutes must not collect thousands
	// of them against the queue's quota, which TA's own posts share
	HWND hwnd = GameWindow();
	if (hwnd && !InterlockedExchange(&s_wakePending, 1) && !PostMessageA(hwnd, s_wakeMsg, 0, 0))
		InterlockedExchange(&s_wakePending, 0);
}

void PipeDriving::CountFrame()
{
	++s_frames;
}

static PipeFrame Frame()
{
	PipeFrame f = {};
	TAdynmemStruct* m = Main();
	f.frame_counter = s_frames;
	if (Readable(&m->ScreenWidth, sizeof m->ScreenWidth) && Readable(&m->ScreenHeight, sizeof m->ScreenHeight))
	{
		f.game_width = (int)m->ScreenWidth;
		f.game_height = (int)m->ScreenHeight;
	}
	f.vp_w = f.game_width;
	f.vp_h = f.game_height;
	return f;
}

// --------------------------------------------------------------------- the polled input hooks
//
// TA and TADR's modules poll the keyboard (GetAsyncKeyState, GetKeyState), the pointer
// (GetCursorPos, TA's mouse thread 0x4C2990 every ~33 ms) and focus (GetFocus). A posted message
// carries none of that, so a held Shift or the pointer's place reach the game only through these
// polls. They are hooked in the exe's import table and in tdraw.dll's own: with the shield on they
// answer from the injected state alone; with it off the real answer, with the injected keys added.

typedef SHORT(WINAPI* PFN_KEYSTATE)(int);
typedef BOOL(WINAPI* PFN_CURSORPOS)(LPPOINT);
typedef HWND(WINAPI* PFN_GETFOCUS)(void);
static PFN_KEYSTATE Real_GetAsyncKeyState, Real_GetKeyState;
static PFN_CURSORPOS Real_GetCursorPos;
static PFN_GETFOCUS Real_GetFocus;

static SHORT WINAPI Hook_GetAsyncKeyState(int vk)
{
	SHORT s = 0;
	if (vk > 0 && vk < 256)
	{
		if (s_down[vk])
			s |= (SHORT)0x8000;
		if (s_async[vk])
		{
			s |= 1;
			s_async[vk] = 0;
		}
	}
	return s_shield ? s : (SHORT)(Real_GetAsyncKeyState(vk) | s);
}

static SHORT WINAPI Hook_GetKeyState(int vk)
{
	SHORT s = 0;
	if (vk > 0 && vk < 256)
		s = (SHORT)((s_down[vk] ? 0x8000 : 0) | (s_toggle[vk] ? 1 : 0));
	return s_shield ? s : (SHORT)(Real_GetKeyState(vk) | (s & 0x8000));
}

// The pointer the pipe has put on the game's window, in its pixels. The screen's centre until the
// first mouse event: (0,0) is an edge, which the scroll poll (0x41CE90) would follow for ever.
static POINT InjectedPointer()
{
	POINT p;
	if (!s_cursorSet)
	{
		PipeFrame f = Frame();
		p.x = f.game_width > 0 ? f.game_width / 2 : 0;
		p.y = f.game_height > 0 ? f.game_height / 2 : 0;
		return p;
	}
	LONG c = s_cursor;
	p.x = (short)(c & 0xFFFF);
	p.y = (short)(c >> 16);
	return p;
}

// The injected pointer, only while the shield is on.
static bool ShieldedPointer(POINT* p)
{
	if (!s_shield || !p)
		return false;
	*p = InjectedPointer();
	return true;
}

static BOOL WINAPI Hook_GetCursorPos(LPPOINT p)
{
	HWND hwnd = PipeDriving::GameWindow();
	if (!hwnd || !ShieldedPointer(p))
		return Real_GetCursorPos(p);
	ClientToScreen(hwnd, p);
	return TRUE;
}

// The pointer while the shield is on, for a caller that does not go through the import.
bool PipeInjectedPointer(POINT* p)
{
	return Real_GetCursorPos && ShieldedPointer(p);
}

// TA's mouse thread reads the pointer at one call, 0x4C2610. cnc-ddraw (ProTA, Total Mayhem and
// Twilight ship it) points the exe's GetCursorPos import at itself after tdraw has, so the call is
// hooked too. With the shield off it goes on to whatever the import holds then: cnc-ddraw's answer
// is the real pointer in the game's pixels.
static const DWORD POINTER_CALL = 0x4C2610, POINTER_SLOT = 0x4FC2E4;

static BOOL WINAPI Hook_EnginePointer(LPPOINT p)
{
	// the thread stores the answer as game pixels, unconverted
	return ShieldedPointer(p) ? TRUE : (*(PFN_CURSORPOS*)POINTER_SLOT)(p);
}

static bool HookPointerCall()
{
	BYTE* at = (BYTE*)POINTER_CALL;
	static const BYTE was[6] = { 0xFF, 0x15, 0xE4, 0xC2, 0x4F, 0x00 };   // call ds:[0x4FC2E4]
	BYTE now[6] = { 0xE8, 0, 0, 0, 0, 0x90 };
	*(DWORD*)(now + 1) = (DWORD)(UINT_PTR)Hook_EnginePointer - (POINTER_CALL + 5);
	DWORD old;
	if (!Readable(at, sizeof was) || memcmp(at, was, sizeof was)
		|| !VirtualProtect(at, sizeof now, PAGE_EXECUTE_READWRITE, &old))
		return false;
	memcpy(at, now, sizeof now);
	VirtualProtect(at, sizeof now, old, &old);
	FlushInstructionCache(GetCurrentProcess(), at, sizeof now);
	return true;
}

static HWND WINAPI Hook_GetFocus(void)
{
	HWND hwnd = PipeDriving::GameWindow();
	return s_shield && hwnd ? hwnd : Real_GetFocus();
}

// One import of `mod`, from user32, pointed at `hook`. Names, not slot addresses: the slot is
// found by walking the module's own import descriptors.
static bool PatchImport(HMODULE mod, const char* name, void* hook)
{
	BYTE* base = (BYTE*)mod;
	IMAGE_DOS_HEADER* dos = (IMAGE_DOS_HEADER*)base;
	if (!base || dos->e_magic != IMAGE_DOS_SIGNATURE)
		return false;
	IMAGE_NT_HEADERS* nt = (IMAGE_NT_HEADERS*)(base + dos->e_lfanew);
	IMAGE_DATA_DIRECTORY dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
	if (!dir.VirtualAddress)
		return false;
	bool done = false;
	for (IMAGE_IMPORT_DESCRIPTOR* d = (IMAGE_IMPORT_DESCRIPTOR*)(base + dir.VirtualAddress); d->Name; ++d)
	{
		if (_stricmp((const char*)(base + d->Name), "user32.dll") || !d->OriginalFirstThunk)
			continue;
		IMAGE_THUNK_DATA* names = (IMAGE_THUNK_DATA*)(base + d->OriginalFirstThunk);
		IMAGE_THUNK_DATA* slots = (IMAGE_THUNK_DATA*)(base + d->FirstThunk);
		for (; names->u1.AddressOfData; ++names, ++slots)
		{
			if (IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal))
				continue;
			IMAGE_IMPORT_BY_NAME* ibn = (IMAGE_IMPORT_BY_NAME*)(base + names->u1.AddressOfData);
			if (strcmp((const char*)ibn->Name, name))
				continue;
			DWORD old;
			if (VirtualProtect(&slots->u1.Function, sizeof(void*), PAGE_READWRITE, &old))
			{
				slots->u1.Function = (DWORD)(UINT_PTR)hook;
				VirtualProtect(&slots->u1.Function, sizeof(void*), old, &old);
				done = true;
			}
		}
	}
	return done;
}

extern "C" IMAGE_DOS_HEADER __ImageBase;

static void InstallInputHooks()
{
	HMODULE user32 = GetModuleHandleA("user32.dll");
	Real_GetAsyncKeyState = (PFN_KEYSTATE)GetProcAddress(user32, "GetAsyncKeyState");
	Real_GetKeyState = (PFN_KEYSTATE)GetProcAddress(user32, "GetKeyState");
	Real_GetCursorPos = (PFN_CURSORPOS)GetProcAddress(user32, "GetCursorPos");
	Real_GetFocus = (PFN_GETFOCUS)GetProcAddress(user32, "GetFocus");
	HMODULE mods[2] = { GetModuleHandleA(NULL), (HMODULE)&__ImageBase };
	for (HMODULE m : mods)
	{
		int n = PatchImport(m, "GetAsyncKeyState", (void*)Hook_GetAsyncKeyState)
			+ PatchImport(m, "GetKeyState", (void*)Hook_GetKeyState)
			+ PatchImport(m, "GetCursorPos", (void*)Hook_GetCursorPos)
			+ PatchImport(m, "GetFocus", (void*)Hook_GetFocus);
		IDDrawSurface::OutptFmtTxt("[DebugPipe] input hooks: %d of 4 in %s", n, m == mods[0] ? "the exe" : "tdraw");
	}
	IDDrawSurface::OutptFmtTxt("[DebugPipe] input hooks: the mouse thread's pointer call %s",
		FloatingHud::OwnsPointer() ? "is the floating HUD's, which asks here first"
		: HookPointerCall() ? "hooked" : "NOT hooked (its bytes differ, or cannot be written)");
}

// ----------------------------------------------------------------------------- delivery
//
// An injected event travels as the pipe's own registered message, so the shield can tell it from
// the hardware's, and TADR's window procedure is called with the real message while s_injecting
// is set: every module of TADR's and then TA's own procedure see it exactly as a player's.

enum { EV_KEY, EV_CHAR, EV_MOUSE };
enum { M_MOVE, M_LDOWN, M_LUP, M_RDOWN, M_RUP, M_MDOWN, M_MUP, M_WHEELUP, M_WHEELDN };
static const short HERE = -32768;       // a mouse event at wherever the pointer is

struct InEvent
{
	unsigned char kind, up;
	unsigned short code;
	short x, y;
	unsigned short tok;                 // the token it came from, for the reply
	bool game;                          // x, y are the game's, not the display's (FloatingHud.h)
};

// Posted events awaiting delivery, by sequence number. A slot is delivered once, and only by the
// message that carries its own number, so nothing stale is ever delivered.
struct Slot
{
	InEvent e;
	unsigned seq;
};
static const unsigned SLOTS = 64;
static Slot s_slot[SLOTS];
static unsigned s_posted, s_delivered;  // sequence numbers, TA's thread only
static unsigned s_deliveredFrame;       // s_frames when s_delivered was delivered
static bool s_injecting;

static void SetKey(int vk, bool down)
{
	int pair = 0;
	switch (vk)
	{   // TA polls VK_SHIFT / VK_CONTROL; keep the generic key and its left-hand twin in step
	case VK_CONTROL: pair = VK_LCONTROL; break;
	case VK_SHIFT: pair = VK_LSHIFT; break;
	case VK_MENU: pair = VK_LMENU; break;
	}
	int both[2] = { vk, pair };
	for (int k : both)
	{
		if (k <= 0 || k > 255)
			continue;
		if (down)
		{
			if (!s_down[k])
				s_toggle[k] ^= 1;
			s_async[k] = 1;
		}
		s_down[k] = down ? 1 : 0;
	}
}

static LRESULT ToGame(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{   // a delivery can nest (a module's handler pumps messages), so each restores what it found
	bool was = s_injecting;
	s_injecting = true;
	LRESULT r = WinProc(hwnd, msg, wp, lp);
	s_injecting = was;
	return r;
}

static void DeliverKey(HWND hwnd, int vk, bool up)
{
	UINT scan = MapVirtualKeyA((UINT)vk, 0);
	LPARAM lp = 1 | ((LPARAM)scan << 16) | (up ? ((LPARAM)3 << 30) : 0);
	SetKey(vk, !up);
	ToGame(hwnd, up ? WM_KEYUP : WM_KEYDOWN, (WPARAM)vk, lp);
	if (!up)
	{
		// the message never passes the game's TranslateMessage, so its character is made here,
		// from the injected modifiers: shift+a types an upper-case A
		BYTE keys[256];
		WORD ch = 0;
		for (int i = 0; i < 256; i++)
			keys[i] = (BYTE)((s_down[i] ? 0x80 : 0) | (s_toggle[i] ? 1 : 0));
		if (ToAscii((UINT)vk, scan, keys, &ch, 0) == 1)
			ToGame(hwnd, WM_CHAR, (WPARAM)(ch & 0xFF), lp);
	}
}

static void DeliverMouse(HWND hwnd, const InEvent& e)
{
	POINT at = InjectedPointer();
	int x = e.x == HERE ? at.x : e.x;
	int y = e.y == HERE ? at.y : e.y;
	PipeFrame f = Frame();
	if (f.game_width > 0 && f.game_height > 0)
	{
		// by now a display pixel, as a hand's is (InputJob::Step)
		const bool floating = FloatingHud::Active();
		x = max(0, min(x, (floating ? FloatingHud::DisplayWidth() : f.game_width) - 1));
		y = max(0, min(y, (floating ? FloatingHud::DisplayHeight() : f.game_height) - 1));
	}
	InterlockedExchange(&s_cursor, (LONG)(((unsigned)y << 16) | ((unsigned)x & 0xFFFF)));
	InterlockedExchange(&s_cursorSet, 1);

	UINT msg = WM_MOUSEMOVE;
	int vk = 0, wheel = 0;
	bool down = false;
	switch (e.code)
	{
	case M_LDOWN: msg = WM_LBUTTONDOWN; vk = VK_LBUTTON; down = true; break;
	case M_LUP: msg = WM_LBUTTONUP; vk = VK_LBUTTON; break;
	case M_RDOWN: msg = WM_RBUTTONDOWN; vk = VK_RBUTTON; down = true; break;
	case M_RUP: msg = WM_RBUTTONUP; vk = VK_RBUTTON; break;
	case M_MDOWN: msg = WM_MBUTTONDOWN; vk = VK_MBUTTON; down = true; break;
	case M_MUP: msg = WM_MBUTTONUP; vk = VK_MBUTTON; break;
	case M_WHEELUP: msg = WM_MOUSEWHEEL; wheel = WHEEL_DELTA; break;
	case M_WHEELDN: msg = WM_MOUSEWHEEL; wheel = -WHEEL_DELTA; break;
	}
	if (vk)
		SetKey(vk, down);
	WPARAM wp = 0;
	if (s_down[VK_LBUTTON]) wp |= MK_LBUTTON;
	if (s_down[VK_RBUTTON]) wp |= MK_RBUTTON;
	if (s_down[VK_MBUTTON]) wp |= MK_MBUTTON;
	if (s_down[VK_SHIFT]) wp |= MK_SHIFT;
	if (s_down[VK_CONTROL]) wp |= MK_CONTROL;
	LPARAM lp = MAKELPARAM(x, y);
	if (wheel)
	{   // a wheel message carries its point in screen coordinates
		POINT p = { x, y };
		ClientToScreen(hwnd, &p);
		wp = MAKEWPARAM((WORD)wp, (WORD)(short)wheel);
		lp = MAKELPARAM(p.x, p.y);
	}
	ToGame(hwnd, msg, wp, lp);
}

static void Deliver(HWND hwnd, const InEvent& e)
{
	if (e.kind == EV_KEY)
		DeliverKey(hwnd, e.code, e.up != 0);
	else if (e.kind == EV_CHAR)
		ToGame(hwnd, WM_CHAR, (WPARAM)e.code, 1);
	else
		DeliverMouse(hwnd, e);
}

// Posts an event behind whatever is already in TA's queue. False when the post failed (the queue
// is full, or the window is gone); nothing is then pending under that number.
static bool Post(HWND hwnd, const InEvent& e, unsigned* seq)
{
	unsigned n = ++s_posted;
	s_slot[n % SLOTS].e = e;
	s_slot[n % SLOTS].seq = n;
	if (!PostMessageA(hwnd, s_injectMsg, (WPARAM)n, 0))
	{
		s_slot[n % SLOTS].seq = 0;
		return false;
	}
	*seq = n;
	return true;
}

static bool IsInputMessage(UINT msg)
{
	return (msg >= WM_KEYFIRST && msg <= WM_KEYLAST) || (msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST)
		|| msg == WM_INPUT || (msg >= WM_NCMOUSEMOVE && msg <= WM_NCXBUTTONDBLCLK);
}

// ------------------------------------------------------------------------------- the batch
//
// THE INVARIANT (Impure's tagpu_input.c, carried over): at most one injected event is in flight,
// and the next is posted only once the engine has consumed it -- read, never timed. An event is
// posted only onto empty rings, and consumed when its message has been delivered (the window
// procedure has pushed what it pushes into the engine's two input rings), two presents have
// followed the delivery (so a whole frame ran between them with the event: a move or a release
// pushes nothing, and the frame is what samples it), and both rings read empty: the frame pops
// each entry and hands it to its handler before it draws. So a modifier is down for exactly the
// events posted between its down and its up. A batch that has not advanced for 60 s ends ABANDONED
// and lets up every key it holds: the ups are posted behind the event in flight, so each up
// follows its down, as Impure's release_held does.

static int TokenVk(const char* t)
{
	if (!t[1] && t[0] >= 'a' && t[0] <= 'z') return 'A' + (t[0] - 'a');
	if (!t[1] && t[0] >= '0' && t[0] <= '9') return t[0];
	static const struct { const char* name; int vk; } names[] = {
		{ "ctrl", VK_CONTROL }, { "shift", VK_SHIFT }, { "alt", VK_MENU },
		{ "lbutton", VK_LBUTTON }, { "rbutton", VK_RBUTTON }, { "mbutton", VK_MBUTTON },
		{ "space", VK_SPACE }, { "return", VK_RETURN }, { "enter", VK_RETURN },
		{ "escape", VK_ESCAPE }, { "esc", VK_ESCAPE }, { "plus", VK_ADD }, { "minus", VK_SUBTRACT },
		{ "up", VK_UP }, { "down", VK_DOWN }, { "left", VK_LEFT }, { "right", VK_RIGHT },
		{ "tab", VK_TAB }, { "period", VK_OEM_PERIOD }, { "comma", VK_OEM_COMMA }, { "pause", VK_PAUSE },
		{ "backslash", VK_OEM_5 }, { "slash", VK_OEM_2 }, { "backspace", VK_BACK }, { "back", VK_BACK },
		{ "delete", VK_DELETE }, { "del", VK_DELETE }, { "home", VK_HOME }, { "end", VK_END },
		{ "insert", VK_INSERT }, { "pageup", VK_PRIOR }, { "pagedown", VK_NEXT },
	};
	for (auto& n : names)
		if (!_stricmp(t, n.name))
			return n.vk;
	if ((t[0] == 'f' || t[0] == 'F') && t[1])
	{
		int n = atoi(t + 1);
		if (n >= 1 && n <= 12 && strspn(t + 1, "0123456789") == strlen(t + 1))
			return VK_F1 + n - 1;
	}
	return 0;
}

// prefix, then n comma-separated integers, then the end of the token: wheel:1,2 is refused, never
// read as wheel:1
static bool Ints(const char* p, const char* prefix, int n, int* v)
{
	size_t k = strlen(prefix);
	if (strncmp(p, prefix, k))
		return false;
	p += k;
	for (int i = 0; i < n; i++)
	{
		char* end;
		long x = strtol(p, &end, 10);
		if (end == p)
			return false;
		v[i] = (int)x;
		p = end;
		if (i + 1 < n && *p++ != ',')
			return false;
	}
	return !*p;
}

class InputJob : public PipeJob
{
public:
	std::vector<InEvent> q;
	std::vector<std::string> toks;
	std::string error;

	bool Parse(std::istringstream& iss)
	{
		std::string t;
		while (iss >> t)
		{
			toks.push_back(t);
			if (!ParseToken(t.c_str()))
			{
				error = "not a token: " + t;
				return false;
			}
			if (q.size() > 4096)
			{
				error = "more than 4096 events";
				return false;
			}
		}
		return true;
	}

	bool Step(PipePoint, std::string& reply) override
	{
		HWND hwnd = PipeDriving::GameWindow();
		if (!hwnd)
			return Stalled(reply);
		int mouse, key;
		if (inflight)
		{
			if (s_delivered != seq || s_frames - s_deliveredFrame < 2)
				return Stalled(reply);
			if (!Rings(&mouse, &key) || mouse || key)
				return Stalled(reply);
			inflight = false;
			++next;
			last = GetTickCount();
		}
		if (next >= q.size())
		{
			char b[96];
			_snprintf_s(b, sizeof b, _TRUNCATE, "OK done %u events", (unsigned)q.size());
			reply = b;
			return true;
		}
		// onto empty rings only: a full ring drops a push (0x4C2E4A), which would then read as consumed
		if (!Rings(&mouse, &key) || mouse || key)
			return Stalled(reply);
		InEvent e = q[next];
		if (e.game && e.kind == EV_MOUSE && e.x != HERE)
		{   // the layout is the one of the last frame: every event before this one has been seen
			POINT p = { e.x, e.y };
			if (!FloatingHud::FrameToScreen(&p))
			{
				reply = "ERR not on the screen: " + toks[e.tok] + " (that part is off, or something covers it)";
				ReleaseHeld();
				return true;
			}
			e.x = (short)p.x;
			e.y = (short)p.y;
		}
		if (!Post(hwnd, e, &seq))
			return Stalled(reply);
		Track(e);
		inflight = true;
		return false;
	}

	void Abandon() override
	{
		ReleaseHeld();
	}

	unsigned Progress() const override
	{
		return (unsigned)next;
	}

private:
	size_t next = 0;
	unsigned seq = 0;
	bool inflight = false;
	DWORD last = GetTickCount();
	unsigned char held[256] = {};
	bool game = true;                   // what the points of the token being read are

	void Push(int kind, int up, int code, int x, int y)
	{
		InEvent e = { (unsigned char)kind, (unsigned char)up, (unsigned short)code, (short)x, (short)y,
			(unsigned short)(toks.size() - 1), game };
		q.push_back(e);
	}

	void Click(int x, int y, bool right)
	{
		Push(EV_MOUSE, 0, M_MOVE, x, y);
		Push(EV_MOUSE, 0, right ? M_RDOWN : M_LDOWN, x, y);
		Push(EV_MOUSE, 0, right ? M_RUP : M_LUP, x, y);
		// parked at the screen's centre: a pointer left at an edge edge-scrolls for ever
		PipeFrame f = Frame();
		game = false;
		if (FloatingHud::Active())
			Push(EV_MOUSE, 0, M_MOVE, FloatingHud::DisplayWidth() / 2, FloatingHud::DisplayHeight() / 2);
		else if (f.game_width > 0 && f.game_height > 0)
			Push(EV_MOUSE, 0, M_MOVE, f.game_width / 2, f.game_height / 2);
	}

	static bool ButtonCodes(int vk, int* down, int* up)
	{
		switch (vk)
		{
		case VK_LBUTTON: *down = M_LDOWN; *up = M_LUP; return true;
		case VK_RBUTTON: *down = M_RDOWN; *up = M_RUP; return true;
		case VK_MBUTTON: *down = M_MDOWN; *up = M_MUP; return true;
		}
		return false;
	}

	bool ParseToken(const char* p)
	{
		int n, vk, bd, bu;
		char c;
		// stacked modifiers: ctrl+d, ctrl+shift+2
		int mods[4], nmods = 0;
		const char* base = p;
		for (;;)
		{
			if (nmods < 4 && !_strnicmp(base, "ctrl+", 5)) { mods[nmods++] = VK_CONTROL; base += 5; }
			else if (nmods < 4 && !_strnicmp(base, "shift+", 6)) { mods[nmods++] = VK_SHIFT; base += 6; }
			else if (nmods < 4 && !_strnicmp(base, "alt+", 4)) { mods[nmods++] = VK_MENU; base += 4; }
			else break;
		}
		if (nmods)
		{
			if (!(vk = TokenVk(base)))
				return false;
			for (int i = 0; i < nmods; i++) Push(EV_KEY, 0, mods[i], 0, 0);
			Push(EV_KEY, 0, vk, 0, 0);
			Push(EV_KEY, 1, vk, 0, 0);
			for (int i = nmods; i-- > 0;) Push(EV_KEY, 1, mods[i], 0, 0);
			return true;
		}
		// A plain token's point is the game's own, as the gadget tree and the roster give them; a
		// d-token's is a pixel of the display. They differ only while the HUD floats over the map.
		game = true;
		if (p[0] == 'd' && (!strncmp(p, "dclick:", 7) || !strncmp(p, "drclick:", 8) || !strncmp(p, "dmove:", 6)
			|| !strncmp(p, "ddown:", 6) || !strncmp(p, "dup:", 4) || !strncmp(p, "dwheel:", 7)))
		{
			game = false;
			++p;
		}
		int v[3];
		if (Ints(p, "mouse:", 2, v) || Ints(p, "pmove:", 2, v) || Ints(p, "move:", 2, v))
		{
			Push(EV_MOUSE, 0, M_MOVE, v[0], v[1]);
			return true;
		}
		if (Ints(p, "click:", 2, v) || Ints(p, "pclick:", 2, v))
		{
			Click(v[0], v[1], false);
			return true;
		}
		if (Ints(p, "rclick:", 2, v) || Ints(p, "prclick:", 2, v))
		{
			Click(v[0], v[1], true);
			return true;
		}
		if (Ints(p, "down:", 2, v) || Ints(p, "up:", 2, v))
		{   // ddown:/dup: -- the left button at a point, no parking: a drag as a hand makes it
			bool up = p[0] == 'u';
			Push(EV_MOUSE, 0, M_MOVE, v[0], v[1]);
			Push(EV_MOUSE, 0, up ? M_LUP : M_LDOWN, v[0], v[1]);
			return true;
		}
		if (Ints(p, "wheel:", 3, v))
		{
			n = v[2];
			if (n < -64 || n > 64) return false;
			Push(EV_MOUSE, 0, M_MOVE, v[0], v[1]);
			for (int i = 0; i < abs(n); i++) Push(EV_MOUSE, 0, n < 0 ? M_WHEELDN : M_WHEELUP, HERE, HERE);
			return true;
		}
		if (Ints(p, "wheel:", 1, v))
		{
			n = v[0];
			if (n < -64 || n > 64) return false;
			for (int i = 0; i < abs(n); i++) Push(EV_MOUSE, 0, n < 0 ? M_WHEELDN : M_WHEELUP, HERE, HERE);
			return true;
		}
		if (!strncmp(p, "char:", 5) && p[5] && !p[6])
		{
			c = p[5];
			Push(EV_CHAR, 0, (unsigned char)c, 0, 0);
			return true;
		}
		if (!_stricmp(p, "click") || !_stricmp(p, "rclick"))
		{
			bool right = p[0] == 'r';
			Push(EV_MOUSE, 0, right ? M_RDOWN : M_LDOWN, HERE, HERE);
			Push(EV_MOUSE, 0, right ? M_RUP : M_LUP, HERE, HERE);
			return true;
		}
		const char* held = NULL;
		bool up = false;
		if (!_strnicmp(p, "down:", 5) || !_strnicmp(p, "keydown:", 8)) held = strchr(p, ':') + 1;
		else if (!_strnicmp(p, "up:", 3) || !_strnicmp(p, "keyup:", 6)) { held = strchr(p, ':') + 1; up = true; }
		if (held)
		{
			if (!(vk = TokenVk(held)))
				return false;
			if (ButtonCodes(vk, &bd, &bu))
				Push(EV_MOUSE, 0, up ? bu : bd, HERE, HERE);
			else
				Push(EV_KEY, up, vk, 0, 0);
			return true;
		}
		if ((vk = TokenVk(p)) != 0)
		{
			if (ButtonCodes(vk, &bd, &bu))
			{
				Push(EV_MOUSE, 0, bd, HERE, HERE);
				Push(EV_MOUSE, 0, bu, HERE, HERE);
			}
			else
			{
				Push(EV_KEY, 0, vk, 0, 0);
				Push(EV_KEY, 1, vk, 0, 0);
			}
			return true;
		}
		return false;
	}

	// what the batch's posted events leave down, so an abandoned batch can let it up
	void Track(const InEvent& e)
	{
		if (e.kind == EV_KEY)
			held[e.code & 0xFF] = !e.up;
		else if (e.kind == EV_MOUSE)
		{
			if (e.code == M_LDOWN || e.code == M_LUP) held[VK_LBUTTON] = e.code == M_LDOWN;
			if (e.code == M_RDOWN || e.code == M_RUP) held[VK_RBUTTON] = e.code == M_RDOWN;
			if (e.code == M_MDOWN || e.code == M_MUP) held[VK_MBUTTON] = e.code == M_MDOWN;
		}
	}

	// The ups go through TA's queue behind the event in flight, never delivered here: a down still
	// in the queue would otherwise arrive after its own up and hold the key for the session. Where
	// they cannot be posted, the shield's state lets the key go, so no poll reads it held.
	void ReleaseHeld()
	{
		HWND hwnd = PipeDriving::GameWindow();
		for (int vk = 1; vk < 256; vk++)
		{
			if (!held[vk])
				continue;
			held[vk] = 0;
			InEvent e = { EV_KEY, 1, (unsigned short)vk, HERE, HERE, 0 };
			int bd, bu;
			if (ButtonCodes(vk, &bd, &bu))
			{
				e.kind = EV_MOUSE;
				e.up = 0;
				e.code = (unsigned short)bu;
			}
			unsigned n;
			if (!hwnd || !Post(hwnd, e, &n))
				SetKey(vk, false);
		}
	}

	// How many entries the engine's mouse and key rings hold, from their own indices; false when
	// either ring's fields do not describe a ring (before 0x4C2BD0 has set them up).
	static bool Rings(int* mouse, int* key)
	{
		const TAProgramStruct* g = TAProgramStruct_PtrPtr ? *TAProgramStruct_PtrPtr : NULL;
		if (!Readable(g, offsetof(TAProgramStruct, MouseEvents_Read) + sizeof g->MouseEvents_Read))
			return false;
		int mcap = g->MouseEvents_Max, mh = g->MouseEvents_Write, mt = g->MouseEvents_Read;
		int kcap = g->Max_InputBuffer, kh = g->Total_InputBuffer, kt = g->ReadCount_InputBuffer;
		if (mcap < 3 || mcap > MR_MAXCAP || mh < 0 || mh >= mcap || mt < 0 || mt >= mcap)
			return false;
		if (kcap < 1 || kcap > KR_MAXCAP || kh < 0 || kh >= kcap || kt < 0 || kt >= kcap)
			return false;
		*mouse = (mh - mt + mcap) % mcap;
		*key = (kh - kt + kcap) % kcap;
		return true;
	}

	bool Stalled(std::string& reply)
	{
		if (GetTickCount() - last < 60000)
			return false;
		const InEvent& e = q[next];
		int mouse = -1, key = -1;
		Rings(&mouse, &key);
		char b[256];
		_snprintf_s(b, sizeof b, _TRUNCATE, "ERR ABANDONED: event %u/%u %s %s mouse=%d key=%d",
			(unsigned)next + 1, (unsigned)q.size(), toks[e.tok].c_str(),
			s_delivered == seq ? "delivered, not consumed" : "not delivered", mouse, key);
		reply = b;
		ReleaseHeld();
		return true;
	}
};

// --------------------------------------------------------------------------- the window

bool PipeDriving::WindowMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM, LRESULT* result)
{
	if (msg == s_wakeMsg)
	{
		*result = 0;
		InterlockedExchange(&s_wakePending, 0);
		DebugPipeServer::DrainQueue(PipePoint::Wake);
		return true;
	}
	if (msg == s_injectMsg)
	{
		*result = 0;
		unsigned seq = (unsigned)wParam;
		Slot& slot = s_slot[seq % SLOTS];
		if (seq && slot.seq == seq)
		{
			slot.seq = 0;
			s_delivered = seq;
			s_deliveredFrame = s_frames;
			Deliver(hwnd, slot.e);
		}
		return true;
	}
	if (s_shield && !s_injecting && IsInputMessage(msg))
	{
		*result = 0;
		return true;
	}
	return false;
}

// -------------------------------------------------------------------------- the camera
//
// While pinned, the eye and the scroll target it eases to are written at every in-play frame
// callback, inside the camera's range (ClampEye). The callback runs at 0x4969CB, after the frame
// has built its list of visible units (0x48BAE0, called at 0x49697B) and before it draws
// (0x4969CD): an eye that moves here rebuilds the list, or the frame would draw the units the old
// view held.

typedef void(__cdecl* PFN_LISTVISIBLE)(void);
static const PFN_LISTVISIBLE ListVisibleUnits = (PFN_LISTVISIBLE)0x0048BAE0;

static volatile LONG s_eyePinned, s_eyeX, s_eyeY;

void PipeDriving::ClampEye(int* x, int* y)
{
	TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
	int lowX = 0, lowY = 0;
	if (SmallMapCameraEnabled())
	{
		const CameraBounds::Margins margins = FloatingHud::CameraMargins();
		lowX = CameraBounds::Minimum(ta->MapSizeX, (int)ta->GameScreenWidth, margins.left, margins.right);
		lowY = CameraBounds::Minimum(ta->MapSizeY, (int)ta->GameScreenHeight, margins.top, margins.bottom);
	}
	*x = max(lowX, min(*x, GetMaxScrollX()));
	*y = max(lowY, min(*y, GetMaxScrollY()));
}

void PipeDriving::OnTick()
{
	if (!s_eyePinned)
		return;
	TAdynmemStruct* m = Main();
	if (!Readable(&m->GameScreenWidth, 8) || !Readable(&m->EyeBallMapXPos, 0x10))
		return;
	int x = s_eyeX, y = s_eyeY;
	ClampEye(&x, &y);
	bool moved = m->EyeBallMapXPos != x || m->EyeBallMapYPos != y;
	m->EyeBallMapXPos = x;
	m->EyeBallMapYPos = y;
	m->MapXScrollingTo = x;
	m->MapYScrollingTo = y;
	if (moved)
		ListVisibleUnits();
}

// --------------------------------------------------------------------------- the roster
//
// The live units, walked on TA's thread at the in-play frame callback (Play), to the array's own
// slot count; a unit's type is its index checked against the def count, its owner used below 10.
// screen= is the 1x projection the engine draws with: x - eye + 128, depth - altitude/2 - eye + 32.

static std::string Roster()
{
	TAdynmemStruct* m = Main();
	std::string out = "OK {";
	if (!Readable(&m->UnitDef, sizeof m->UnitDef))
		return "ERR no game structure";
	UnitStruct* units = m->BeginUnitsArray_p;
	unsigned slots = m->UnitArraySlots;
	unsigned count = m->UNITINFOCount;
	UnitDefStruct* defs = m->UnitDef;
	int eyeX = m->EyeBallMapXPos, eyeY = m->EyeBallMapYPos;
	jp(&out, "\"eye\":[%d,%d],\"me\":%d,\"units\":[", eyeX, eyeY, (unsigned char)m->LocalHumanPlayer_PlayerID);
	int alive = 0;
	for (unsigned i = 0; units && i < slots; i++)
	{
		UnitStruct* u = &units[i];
		if (!Readable(u, sizeof *u) || !(u->UnitSelected & ST_ALIVE))
			continue;
		unsigned owner = u->cOwnerID;
		int type = (short)u->UnitID;
		if (owner >= 10 || type < 0 || (unsigned)type >= count)
			continue;
		const UnitDefStruct* def = &defs[type];
		if (!Readable(def, sizeof *def))
			continue;
		char name[0x21];
		memcpy(name, def->UnitName, 0x20);
		name[0x20] = 0;
		for (char* c = name; *c; c++)
			if ((unsigned char)*c < 0x20 || (unsigned char)*c >= 0x7F || *c == '"' || *c == '\\')
				*c = '?';
		int wx = (short)u->XPos, wz = (short)u->ZPos, wy = (short)u->YPos;
		jp(&out, "%s{\"id\":%d,\"type\":\"%s\",\"owner\":%u,\"engine_index\":%u,\"world\":[%d,%d],\"height\":%d,"
			"\"screen\":[%d,%d],\"nano\":%.2f}", alive ? "," : "", alive + 1, name, owner,
			(unsigned short)u->UnitInGameIndex, wx, wy, wz, wx - eyeX + 128, wy - wz / 2 - eyeY + 32,
			u->Nanoframe);
		alive++;
	}
	jp(&out, "],\"alive\":%d}", alive);
	return out;
}

// --------------------------------------------------------------------------- switches
//
// SoftwareDebugMode, read, changed and written in one visit on TA's thread: the engine flips the
// same word from its own cheat codes, so the change is never split across two pipe calls. The bit
// names are tacli's (tasim_wire.c's tasim_wire_switches).

static const struct { const char* name; unsigned bit; } s_switches[] = {
	{ "drop", 0x1 }, { "cheats", 0x2 }, { "selboxes", 0x4 }, { "invulnfeatures", 0x8 },
	{ "noshake", 0x10 }, { "clock", 0x40 }, { "doubleshot", 0x80 }, { "halfshot", 0x100 },
	{ "radar", 0x200 }, { "shootall", 0x400 },
};

static std::string Switches(std::istringstream& iss)
{
	TAdynmemStruct* m = Main();
	if (!Writable(&m->SoftwareDebugMode, sizeof m->SoftwareDebugMode))
		return "OK {\"ok\":0,\"note\":\"no game structure yet\"}";
	unsigned short* sw = (unsigned short*)&m->SoftwareDebugMode;
	unsigned before = *sw, after = before;
	std::string t, bad;
	while (iss >> t)
	{
		size_t eq = t.find('=');
		bool found = false;
		if (eq != std::string::npos && (t.substr(eq + 1) == "0" || t.substr(eq + 1) == "1"))
			for (auto& w : s_switches)
				if (!_stricmp(t.substr(0, eq).c_str(), w.name))
				{
					after = t[eq + 1] == '1' ? after | w.bit : after & ~w.bit;
					found = true;
				}
		if (!found)
			bad = t.substr(0, eq);
	}
	if (bad.empty())
		*sw = (unsigned short)after;
	std::string out = "OK ";
	jp(&out, "{\"ok\":%d,\"before\":%u,\"after\":%u,\"bits\":{", bad.empty() ? 1 : 0, before, (unsigned)*sw);
	for (size_t i = 0; i < sizeof s_switches / sizeof *s_switches; i++)
		jp(&out, "%s\"%s\":%s", i ? "," : "", s_switches[i].name, (*sw & s_switches[i].bit) ? "true" : "false");
	jc(&out, '}');
	if (!bad.empty())
	{
		for (char& c : bad)
			if ((unsigned char)c < 0x20 || c == '"' || c == '\\')
				c = '?';
		jp(&out, ",\"error\":\"%.31s\"", bad.c_str());
	}
	jc(&out, '}');
	return out;
}

// --------------------------------------------------------------------------- commands

struct Command
{
	const char* name;
	PipeWhere where;
	DWORD timeoutMs;
};

static const Command s_commands[] = {
	{ "hello", PipeWhere::Direct, 5000 },
	{ "shield", PipeWhere::Any, 5000 },
	{ "input", PipeWhere::Any, 75000 },     // without progress; the batch's own 60 s stall rule ends it first
	{ "screen", PipeWhere::Any, 5000 },
	{ "gui", PipeWhere::Any, 5000 },
	{ "units", PipeWhere::Any, 5000 },      // walks the units for its commanders only in play
	{ "features", PipeWhere::Any, 5000 },
	{ "write_bytes", PipeWhere::Any, 5000 },
	{ "eye", PipeWhere::Any, 5000 },
	{ "switches", PipeWhere::Any, 5000 },
	{ "roster", PipeWhere::Play, 10000 },
#if EXTRA_WEAPONS_ENABLE
	{ "weapons", PipeWhere::Play, 10000 },
	{ "fake_shot", PipeWhere::Any, 5000 },  // the battle room too
	{ "fake_patch", PipeWhere::Any, 5000 }, // the menu, before a game loads its units
#endif
	{ "scenario_apply", PipeWhere::Play, 60000 },
#if COB_INTERPRETER_ENABLE
	{ "script_trace", PipeWhere::Play, 5000 },
#endif
};

bool PipeDriving::Knows(const std::string& cmd, PipeWhere* where, DWORD* timeoutMs)
{
	for (auto& c : s_commands)
		if (cmd == c.name)
		{
			*where = c.where;
			*timeoutMs = c.timeoutMs;
			// the catalogue's commanders need the unit array, which only a Play drain may walk;
			// the drain asks again, so this is decided by the state where the command runs
			if (cmd == "units" && DataShare->TAProgress == TAInGame)
				*where = PipeWhere::Play;
			return true;
		}
	return false;
}

bool PipeDriving::LoaderSafe(const std::string& cmd)
{
	return cmd == "hello" || cmd == "shield" || cmd == "input" || cmd == "screen";
}

bool PipeDriving::Loading()
{   // the load state, or the loader's flags (main+0x38D75: bit 0 set at 0x49832A after its start,
	// bit 1 its last store at 0x497C5F, both cleared only by the in-play entry's bulk store at
	// 0x498480, after state 6) saying it has started and not finished, whatever state a path left.
	// x86 keeps the loader's stores in order, so its last one seen means every earlier one is.
	TAdynmemStruct* m = Main();
	if (!Readable(&m->State_GUI_CallBack, 4) || !Readable(&m->LoadFlags, sizeof m->LoadFlags))
		return false;
	return m->State_GUI_CallBack == 5 || (m->LoadFlags & 3) == 1;
}

void PipeDriving::AfterFault()
{
	s_injecting = false;
}

static int Hex(char c)
{
	return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

std::string PipeDriving::Execute(const std::string& line, PipePoint at, std::unique_ptr<PipeJob>& job)
{
	std::istringstream iss(line);
	std::string cmd;
	iss >> cmd;
	s_inPlay = at == PipePoint::Tick;
	struct Clear { ~Clear() { s_inPlay = false; } } clear;

	if (cmd == "hello")
	{
		std::string out = "OK tadr-pipe 1";
		for (auto& c : s_commands)
			out += std::string(" ") + c.name;
		return out;
	}
	if (cmd == "shield")
	{
		std::string v;
		if (iss >> v)
		{
			if (v != "on" && v != "off")
				return "ERR shield on|off";
			InterlockedExchange(&s_shield, v == "on");
			if (v == "off")
			{   // the injected keys go with it, or the game would read them held for ever
				memset((void*)s_down, 0, sizeof s_down);
				memset((void*)s_async, 0, sizeof s_async);
			}
		}
		return s_shield ? "OK on" : "OK off";
	}
	if (cmd == "input")
	{
		std::unique_ptr<InputJob> j(new InputJob);
		if (!j->Parse(iss))
			return "ERR " + j->error;
		if (j->q.empty())
			return "OK done 0 events";
		job = std::move(j);
		return "";
	}
	if (cmd == "screen")
	{
		PipeFrame f = Frame();
		char b[64];
		_snprintf_s(b, sizeof b, _TRUNCATE, "OK %d %d frame=%u", f.game_width, f.game_height, f.frame_counter);
		return b;
	}
	if (cmd == "gui" || cmd == "units" || cmd == "features")
	{
		PipeFrame f = Frame();
		std::string out = "OK ";
		if (cmd == "gui")
			PipeGuiSnapshot(&f, &out);
		else if (cmd == "units")
			PipeCatalogueUnits(&f, &out);
		else
			PipeCatalogueFeatures(&f, &out);
		return out;
	}
	if (cmd == "write_bytes")
	{
		// write_bytes <hex address> <hex bytes>: at most 64, into memory that is committed and
		// writable, on TA's thread
		std::string a, hex;
		if (!(iss >> a >> hex) || hex.size() % 2 || hex.empty() || hex.size() > 128)
			return "ERR write_bytes <addr> <hex bytes, at most 64>";
		unsigned char buf[64];
		size_t n = hex.size() / 2;
		for (size_t i = 0; i < n; i++)
		{
			int h = Hex(hex[2 * i]), l = Hex(hex[2 * i + 1]);
			if (h < 0 || l < 0)
				return "ERR not hex: " + hex;
			buf[i] = (unsigned char)(h << 4 | l);
		}
		char* addr = (char*)(UINT_PTR)strtoul(a.c_str(), NULL, 16);
		if (!Writable(addr, n))
			return "ERR unwritable";
		memcpy(addr, buf, n);
		return "OK";
	}
	if (cmd == "eye")
	{
		std::string a;
		if (!(iss >> a))
			return s_eyePinned ? "OK pinned" : "OK free";
		if (a == "release")
		{
			InterlockedExchange(&s_eyePinned, 0);
			return "OK free";
		}
		int y;
		if (!(iss >> y))
			return "ERR eye <x> <y> | eye release";
		InterlockedExchange(&s_eyeX, atoi(a.c_str()));
		InterlockedExchange(&s_eyeY, y);
		InterlockedExchange(&s_eyePinned, 1);
		return "OK pinned";
	}
	if (cmd == "roster")
		return Roster();
#if EXTRA_WEAPONS_ENABLE
	if (cmd == "weapons")
	{
		std::string which;
		std::getline(iss, which);
		return "OK " + ExtraWeapons::Describe(which);
	}
	if (cmd == "fake_patch")
		return ExtraWeapons::PatchAsAnotherDll() ? "OK patched" : "ERR not patched";
	if (cmd == "fake_shot")
	{
		unsigned shooter, target, slot, weapon;
		if (!(iss >> shooter >> target >> slot >> weapon))
			return "ERR fake_shot <shooter> <target> <slot> <weapon id> [<the payload's weapon id>]";
		unsigned payload;
		if (!(iss >> payload))
			payload = weapon;
		return WeaponFiredExt::SendShot(shooter, target, slot, weapon, payload) ? "OK sent" : "ERR not sent";
	}
#endif
	if (cmd == "switches")
		return Switches(iss);
#if COB_INTERPRETER_ENABLE
	if (cmd == "script_trace")
	{
		std::string verb, file;
		iss >> verb >> file;
		return ScriptTrace::Command(verb, file);
	}
#endif
	if (cmd == "scenario_apply")
	{
		std::string path, err;
		if (!(iss >> path))
			return "ERR scenario_apply <wire file in the game folder>";
		job = PipeScenarioApply(path, err);
		return job ? "" : "ERR " + err;
	}
	return "ERR unknown command";
}

void PipeDriving::Start()
{
	s_wakeMsg = RegisterWindowMessageA("TADR_DEBUG_PIPE_WAKE");
	s_injectMsg = RegisterWindowMessageA("TADR_DEBUG_PIPE_INPUT");
	char v[8];
	if (GetEnvironmentVariableA("TADR_PIPE_SHIELD", v, sizeof v) && v[0] == '1')
		s_shield = 1;
	InstallInputHooks();
	GameTickHook::GetInstance()->addCallback([](int) {
		PipeDriving::OnTick();
		PipeScenarioTick();
		DebugPipeServer::DrainQueue(PipePoint::Tick);
	});
	IDDrawSurface::OutptFmtTxt("[DebugPipe] driving: shield %s", s_shield ? "on" : "off");
}

#endif // TADR_DEBUG_PIPE
