#include "PacketChatRouter.h"
#include "iddrawsurface.h"
#include "tamem.h"

#include <cstring>

namespace
{
	// Packet_Dispatcher (0x453D40) saves hapinet.fromDpid to [esp+0x1C] at 0x453DB7
	// (89 74 24 1C = mov dword ptr [esp+1Ch], esi) and keeps the same ESP at 0x45522E.
	constexpr DWORD kFromDpidSaveSite = 0x00453DB7u;
	constexpr unsigned char kFromDpidSaveStock[4] = { 0x89, 0x74, 0x24, 0x1C };
}

PacketChatRouter* PacketChatRouter::m_instance = nullptr;

PacketChatRouter* PacketChatRouter::GetInstance()
{
	if (!m_instance)
		m_instance = new PacketChatRouter();
	return m_instance;
}

PacketChatRouter::PacketChatRouter()
{
	m_useStackFromDpid =
		(std::memcmp(reinterpret_cast<const void*>(kFromDpidSaveSite),
			kFromDpidSaveStock, sizeof(kFromDpidSaveStock)) == 0);

	// Hook at Packet_Chat_0x05 entry @ 0x45522E, 5 bytes:
	//   83 3B 00 0F 84  =  cmp [ebx+PlayerStruct.PlayerActive], 0; jz near
	m_hook.reset(new InlineSingleHook(0x45522e, 5, INLINE_5BYTESLAGGERJMP, PacketChatProc));
}

void PacketChatRouter::RegisterHandler(unsigned char msgId, Handler handler, bool fireInDemo,
	bool fireForWatchers)
{
	m_handlers[msgId] = HandlerEntry{ std::move(handler), fireInDemo, fireForWatchers };
}

void PacketChatRouter::RegisterChatHandler(ChatHandler handler)
{
	m_chatHandlers.push_back(std::move(handler));
}

int __stdcall PacketChatRouter::PacketChatProc(PInlineX86StackBuffer pBuf)
{
	TAdynmemStruct* taPtr = *(TAdynmemStruct**)0x00511de8;
	if (!taPtr || !DataShare)
		return 0;
	const bool playingDemo = DataShare->PlayingDemo != 0;
	bool watching = false;
	if (!playingDemo)
	{
		const unsigned local = taPtr->LocalHumanPlayer_PlayerID;
		if (local >= 10)
			return 0;
		const PlayerStruct& me = taPtr->Players[local];
		if (!me.PlayerActive || me.DirectPlayID == 0 || !me.PlayerInfo)
			return 0;
		watching = (me.PlayerInfo->PropertyMask & WATCH) != 0;
	}

	const unsigned char* pkt = (const unsigned char*)taPtr->PacketBuffer_p;
	if (!pkt || pkt[0] != 0x05)
		return 0;

	// Read Packet_Dispatcher's per-frame stack copy of fromDpid ([esp+0x1C]) rather than
	// shared taPtr->hapinet.fromDpid so concurrent state-5 pumps on the loader and game
	// threads cannot cross-contaminate chat/hijack sender attribution.
	PacketChatRouter* self = GetInstance();
	const unsigned fromDpid = (self->m_useStackFromDpid && pBuf && pBuf->Esp)
		? *reinterpret_cast<const unsigned*>(pBuf->Esp + 0x1Cu)
		: taPtr->hapinet.fromDpid;

	if (pkt[1] == 0x00)
	{
		// Custom empty-chat packet: route by msgId
		unsigned char msgId = pkt[2];
		auto& handlers = self->m_handlers;
		auto it = handlers.find(msgId);
		if (it != handlers.end() && (!playingDemo || it->second.fireInDemo)
		    && (!watching || it->second.fireForWatchers))
			it->second.handler(fromDpid, pkt);
	}
	else if (!playingDemo && !watching)
	{
		// Regular chat message: text starts at pkt+1.
		// Chat handlers don't currently distinguish demo vs live; suppress
		// them in demo to preserve historical behaviour.
		const char* text = (const char*)(pkt + 1);
		for (auto& h : self->m_chatHandlers)
			h(fromDpid, text);
	}

	return 0;
}
