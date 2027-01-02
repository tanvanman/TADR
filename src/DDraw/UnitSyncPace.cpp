#include "UnitSyncPace.h"

#include <windows.h>

#include <algorithm>
#include <cstring>
#include <memory>
#include <vector>

#include "LagSwitchGuard.h"
#include "StockCode.h"
#include "UnitSyncPlayout.h"
#include "config.h"
#include "hook/hook.h"
#include "iddrawsurface.h"
#include "tafunctions.h"
#include "tamem.h"

namespace
{
	const DWORD kNoMessages = 0x887700BEu, kTooSmall = 0x8877001Eu;     // DPERR_NOMESSAGES, DPERR_BUFFERTOOSMALL
	typedef DWORD (__fastcall* ReceiveFn)(void* self, int, HAPINETStruct* net, BYTE* buffer, DWORD* size);
	const ReceiveFn EngineReceive = reinterpret_cast<ReceiveFn>(0x00462F30u);

	// sete al / push eax / mov eax,[esp+18h]: whether the splitter spreads a datagram's messages over the ticks since the last one
	const DWORD kSpreadSite = 0x00463480u;
	const BYTE kSpreadStock[] = { 0x0F, 0x94, 0xC0, 0x50, 0x8B, 0x44, 0x24, 0x18 };
	DWORD g_spreadOn = 0x00463488u;
	DWORD g_spread = 1;
	std::unique_ptr<SingleHook> g_spreadHook;

	struct Sender { unsigned id; UnitPlayout::Queue queue; };       // a recording's tenth player has an id too: TenPlayerReplay.cpp
	std::vector<Sender> g_senders;
	// DirectPlay's own messages: a player came or went. One points into the block it was received in, and the next message goes
	// into the same (0x463012, 0x4630C7): none is taken from the engine before it has been handed out, as the engine does it.
	UnitPlayout::Queue g_system;
	std::vector<BYTE> g_buffer(0x2000);
	int g_tick = -1;
	DWORD g_tickAt = 0;

	// The game goes on, or a recording of one.
	bool Playing()
	{
		const TAdynmemStruct* const ta = *TAmainStruct_PtrPtr;
		return ta && DataShare && DataShare->TAProgress == TAInGame && ta->GameTime > 0;
	}

	UnitPlayout::Queue& Of(unsigned id)
	{
		for (Sender& s : g_senders)
			if (s.id == id)
				return s.queue;
		g_senders.push_back({ id, UnitPlayout::Queue(DataShare->PlayingDemo != 0) });
		return g_senders.back().queue;
	}

	DWORD HandOut(unsigned from, UnitPlayout::Queue& queue, const UnitPlayout::Message& m, HAPINETStruct* net, BYTE* buffer, DWORD* size)
	{
		const DWORD room = *size;
		*size = static_cast<DWORD>(m.bytes.size());
		if (*size > room)
			return kTooSmall;
		net->fromDpid = from;
		net->toDpid = m.to;
		std::copy(m.bytes.begin(), m.bytes.end(), buffer);
		queue.Pop();
		return 0;
	}
}

static __declspec(naked) void SpreadStub()
{
	__asm
	{
		sete al
		and  eax, g_spread
		push eax
		mov  eax, [esp + 0x18]
		jmp  dword ptr [g_spreadOn]
	}
}

namespace UnitSyncPace
{
	unsigned long Receive(void* self, HAPINETStruct* net, unsigned char* buffer, unsigned long* size)
	{
		const bool playing = g_spreadHook && Playing();
		g_spread = !playing;
		if (!playing)
		{
			g_senders.clear();                  // what waited when the game was left is no message of the next one
			g_system = UnitPlayout::Queue();
			return EngineReceive(self, 0, net, buffer, size);
		}
		const int now = static_cast<int>((*TAmainStruct_PtrPtr)->GameTime);
		while (g_system.Empty())
		{
			DWORD length = static_cast<DWORD>(g_buffer.size());
			const DWORD result = EngineReceive(self, 0, net, &g_buffer[0], &length);
			if (result == kTooSmall && length > g_buffer.size() && length < 0x100000)
			{
				g_buffer.resize(length);
				continue;
			}
			if (result != 0)
				break;
			if (net->fromDpid == 0)             // what was sent before it goes first
			{
				for (Sender& s : g_senders)
					s.queue.Release(now);
			}
			(net->fromDpid ? Of(net->fromDpid) : g_system).Add(now, net->toDpid, &g_buffer[0], length);
		}
		// Paused, or waiting for a player: the clock stands, and the message that ends it must come through. So it must while
		// LagSwitchGuard has the game stand still, with a tick now and then to hear whether the connection is back.
		const DWORD clock = GetTickCount();
		if (now != g_tick)
		{
			g_tick = now;
			g_tickAt = clock;
		}
		bool all = clock - g_tickAt > 200;
#if LAG_SWITCH_GUARD_ENABLE
		all = all || LagSwitchGuard::GetInstance()->IsFrozen();
#endif
		for (Sender& s : g_senders)
			if (const UnitPlayout::Message* const m = s.queue.Next(now, all))
				return HandOut(s.id, s.queue, *m, net, buffer, size);
		if (const UnitPlayout::Message* const m = g_system.Next(now, all))
			return HandOut(0, g_system, *m, net, buffer, size);
		return kNoMessages;
	}

	void Install()
	{
		if (g_spreadHook)
			return;
		if (std::memcmp(reinterpret_cast<const void*>(kSpreadSite), kSpreadStock, sizeof(kSpreadStock)) != 0 ||
			!StockCode::Jump(g_spreadHook, kSpreadSite, sizeof(kSpreadStock), SpreadStub))
		{
			g_spreadHook.reset();
			IDDrawSurface::OutptFmtTxt("[UnitSyncPace] DISABLED: 0x%08X is not the stock code", kSpreadSite);
			return;
		}
		IDDrawSurface::OutptFmtTxt("[UnitSyncPace] installed at 0x%08X, read back OK", kSpreadSite);
	}

	void Shutdown()
	{
		g_spreadHook.reset();
	}
}
