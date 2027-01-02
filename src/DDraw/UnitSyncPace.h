#pragma once

struct HAPINETStruct;

// In a network game, plays each player's messages evenly. A remote unit makes one step for every 0x2C of its owner's, in
// the tick the message is taken in. The engine takes in what is left of a datagram at once when the next one comes, so
// messages that come unevenly made the units stand still for a tick or two and then jump. Here they wait for a tick or
// more, as long as the connection needs (UnitSyncPlayout.h), and are taken in one a tick, in order.
//
// A replay is a network game with the replayer, which sends each recorded datagram by a clock of its own, in the order they
// reached whoever recorded them. So it needs this as much, and may wait longer.
//
// NetTransportGuard, which owns the call that takes the next message (0x453520), asks Receive() in place of the engine.
namespace UnitSyncPace
{
	void Install();
	void Shutdown();
	unsigned long Receive(void* self, HAPINETStruct* net, unsigned char* buffer, unsigned long* size);
}
