#pragma once

// Fuzzes the handling of network messages inside a running game. test/net_fuzz.py builds and drives it;
// CI does not run it.
//
// It works on this process only: it queues altered copies of messages the game has just received behind
// the real ones, and has no way to send. It exists only in a build with TADR_NET_FUZZ (the #else below is
// all that others have of it), and does nothing there without a netfuzz.txt beside the exe. Every message is written to netfuzz.log before the game
// handles it, and the seed is in the first line, so what a crash came from can be read there.

#include <windows.h>

struct HAPINETStruct;

#ifdef TADR_NET_FUZZ

namespace NetFuzz
{
	// False only when netfuzz.txt says guards=0, the control: the engine without the network guards.
	bool GuardsOn();

	// Gives the next queued message, as the receive call would. False when there is none.
	bool Pending(HAPINETStruct* net, BYTE* buffer, DWORD* size);

	// A message from the network: remembers it, and may queue others after it.
	void OnMessage(HAPINETStruct* net, const BYTE* buffer, DWORD size);
}

#else

namespace NetFuzz
{
	inline bool GuardsOn() { return true; }
	inline bool Pending(HAPINETStruct*, BYTE*, DWORD*) { return false; }
	inline void OnMessage(HAPINETStruct*, const BYTE*, DWORD) {}
}

#endif
