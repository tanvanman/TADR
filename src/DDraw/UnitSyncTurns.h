#pragma once

// UnitSyncTurns -- every moving unit of a big army reaches the other players, the ones they need most first.
//
// Root cause in stock TotalA.exe:
//   - In a network game 0x48B710 sends one 0x2C message a tick for each player this machine runs. It
//     lists the units whose course changed since they were last sent (the dirty test, vtable +0x1C), then
//     adds the full state of one unit, slot GameTime % units per player.
//   - The list starts at the player's first slot every tick (0x48B766) and ends once the message holds
//     0x200 bytes (0x48B7F6): about 33 ground units. While more than that change course each tick, the
//     units in the high slots are not listed at all. The other players then see them only when their
//     full state comes round, once in as many ticks as the unit limit: 50 seconds at 1500. Until then
//     their copies walk an old course, or stand still, and jump when it comes.
//
// Fix, in what is sent alone:
//   - Aircraft go first, each again in a later message, as a lost one is not sent again and nothing else says where
//     they fly to. Then ground units held up or free again, then new paths, and last what repeats the entry
//     before, a quarter of all. Of each kind the list starts at the unit the last tick had no room for, and goes round
//     the player's slots. No unit waits for ever. UnitSyncOrder.h has the order.
//   - The message is filled to 960 bytes, about 59 ground units, instead of 512, less what UnitSyncTail asks for. With
//     more, TA Forever's relay would hold the army up at every lost datagram (kMostBytes in UnitSyncOrder.h).
//   - The send queue let a message join those that waited as long as these had fewer than 1066 bytes (0x462716), and so made
//     datagrams of up to twice that. Now it sends what waits first if the message would take it over the relay's limit.
//   - The point an aircraft in a fight flies to is sent as it was before the owner's last step: the copy moves it on
//     once more before it uses it (0x44EA60), and so was always one step ahead.
//
// The message is the one the engine writes, one a tick, so every reader takes it as before: the engine's
// receiver 0x48B920 places an entry by its slot, in any order, and its reader has no limit of its own; the
// recorder and the replayer count one tick for each message. Nothing has to be agreed with a player without
// this: he has the units nearer their places, though on a poor connection they move less evenly for him.
//
// More messages a tick would be faster still, and are not sent: a receiver steps the sender's units once
// for each message (0x48BA28), and a recording keeps the tick of a packet's first message only and adds one
// for each further one, so both would have to know.

namespace UnitSyncTurns
{
	// Patches nothing unless all it relies on is the stock code.
	void Install();
	void Shutdown();
}
