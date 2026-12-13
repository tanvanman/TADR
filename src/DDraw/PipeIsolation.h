#pragma once

#ifdef TADR_DEBUG_PIPE

#include <windows.h>

// What sets a game the tadr-drive skill launches apart from the player's own game and from the
// other instances on one desktop. Each part acts only when `tadr-cli launch` set its variable, so a
// game started any other way -- this build included -- runs exactly as it would without it.
namespace PipeIsolation
{
	// First in DLL_PROCESS_ATTACH, before anything in the process reads the registry or names a
	// kernel object: TADR_REGISTRY_HIVE (the instance's registry) and TADR_NAME_SUFFIX (the
	// instance's named objects). Either one that cannot be honoured ends the game.
	void AtProcessAttach();

	// TA's window, once it exists: TADR_INSTANCE in its title, so instances are told apart on a
	// desktop and in the taskbar.
	void NameWindow(HWND wnd);
}

#endif
