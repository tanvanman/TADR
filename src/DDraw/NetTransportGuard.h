#pragma once

// Bounds for what arrives from the network before the engine acts on it: the frame's contents, each
// message cut out of it, and the games listed in the multiplayer browser. A frame, message or game
// that does not fit is dropped; all others are handled as before. See NetFrame.h for the limits.
namespace NetTransportGuard
{
	void Install();

	void Shutdown();
}
