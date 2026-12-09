#pragma once

#ifdef TADR_DEBUG_PIPE

// PipeDriving: the commands that drive a game through the debug pipe the way tacli drives one --
// input batches the engine acknowledges, a shield against the hardware keyboard and mouse, the
// gadget tree, the catalogues, the roster, the camera, memory writes and scenarios.
//
// THE THREAD RULE. TA's own thread (the one that owns its window) is the only one that calls the
// engine, writes its memory or walks a structure the engine changes. So a command declares where
// it runs, and DebugPipeServer runs it only there:
//   Direct  the pipe thread: nothing of the engine's, or a single read through ReadProcessMemory
//   Any     TA's thread at a frame (IDDrawSurface::Unlock) or at the wake message the pipe posts to
//           TA's window, which its message loop dispatches in every state the loop runs in
//   Play    TA's thread at the in-play frame callback (GameTickHook, 0x4969CB), where the unit
//           array is the game thread's alone; refused outside a game
//
// THE LOADER. While a level loads, a second thread (started at 0x4982CA) writes the main
// structure: it reallocates the feature defs, frees GUI windows. TA's thread keeps dispatching
// messages, so an Any command could run beside it. The loader lives inside the engine's state 5
// (main+0x391F1, State_GUI_CallBack): the state-5 handler starts it, and writes state 6 at
// 0x498445 only after the loader's last act (bit 1 of main+0x38D75, 0x497C5F). So a command that
// walks or writes engine memory waits while TA's thread reads state 5, or the loader's flags read
// started (bit 0) and not finished (bit 1) -- the second holds whatever state a path that leaves
// the load early writes, as nothing clears the flags before the in-play entry. Only input, screen, shield and hello run
// then: input is what a hand does during a load, and the others touch nothing of the engine's.

#include <windows.h>
#include <memory>
#include <string>

enum class PipeWhere { Direct, Any, Play };
enum class PipePoint { Frame, Wake, Tick };

// A command that finishes at a later drain: Step is called at each drain on TA's thread until it
// returns true with its reply set. Abandon runs, on TA's thread, when its waiter gave up.
struct PipeJob
{
	virtual ~PipeJob() {}
	virtual bool Step(PipePoint at, std::string& reply) = 0;
	virtual void Abandon() {}
	// Advances while the job is making headway; its waiter's bound counts from the last advance.
	virtual unsigned Progress() const { return 0; }
};

namespace PipeDriving
{
	// At DebugPipeServer::Start: the input hooks, the tick callback, the shield from TADR_PIPE_SHIELD.
	void Start();

	// The command is one of these, where it runs and how long its waiter waits for it (ms).
	// Where is decided again at the drain, on TA's thread, from the state there.
	bool Knows(const std::string& cmd, PipeWhere* where, DWORD* timeoutMs);
	// A command that may run while the loader can (THE LOADER), and whether it can now: TA's thread.
	bool LoaderSafe(const std::string& cmd);
	bool Loading();
	std::string Execute(const std::string& line, PipePoint at, std::unique_ptr<PipeJob>& job);

	// The first thing TADR's window procedure does: the wake message, the injected input, the
	// shield. True when the message was taken, with its result.
	bool WindowMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, LRESULT* result);

	// TA's window, and whether the calling thread is the one that owns it.
	HWND GameWindow();
	bool OnGameThread();

	// Ask TA's thread to drain the queue: a message to its window, at most one in its queue.
	void Wake();

	// IDDrawSurface::Unlock on TA's thread, once per call: the frame the engine has just run.
	// The gadget snapshot reports it, and an injected event counts as consumed only after one.
	void CountFrame();

	// The in-play frame callback, before the queue drains there: the camera pin.
	void OnTick();

	// The camera's range on each axis, as TADR's own clamp has it (CameraBounds, GetMaxScroll*):
	// the scroll extent main+0x1422B/+0x1422F less the view, centred on an undersized axis when
	// the small-map camera is on.
	void ClampEye(int* x, int* y);

	// After a fault was caught in a command: the delivery flag the fault may have left set.
	void AfterFault();
}

#endif // TADR_DEBUG_PIPE
