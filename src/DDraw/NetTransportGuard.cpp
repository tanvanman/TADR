#include "NetTransportGuard.h"

#include <windows.h>

#include <cstddef>
#include <memory>

#include "FunctionPatch.h"
#include "NetFrame.h"
#include "StockCode.h"
#include "UnitSyncPace.h"
#include "config.h"
#include "hook/hook.h"
#include "iddrawsurface.h"
#include "tafunctions.h"
#include "tamem.h"
#include "test/NetFuzz.h"

static_assert(sizeof(GameListRow::Name) == NetFrame::kGameNameSize, "GameListRow::Name's size");

// Read by the stubs below, whose literal offset is PacketBuffer_p's.
static_assert(offsetof(TAdynmemStruct, PacketBuffer_p) == 0x2A38, "TAdynmemStruct::PacketBuffer_p moved");

namespace
{
	// Once per kind: these arrive as fast as a peer sends them.
	enum Dropped { kFrame, kLongMessage, kShortMessage, kGame, kDroppedKinds };
	volatile LONG g_logged[kDroppedKinds];

	void __stdcall LogDrop(int kind)
	{
		static const char* const what[kDroppedKinds] = {
			"a frame that is cut short or does not fit",
			"a message longer than the engine's buffer",
			"a message shorter than its code needs",
			"games beyond the list's 20",
		};
		if (InterlockedExchange(&g_logged[kind], 1) == 0)
			IDDrawSurface::OutptFmtTxt("[NetTransportGuard] dropped %s; more of these are not logged", what[kind]);
	}

	const DWORD kNoMessages = 0x887700BEu;    // DPERR_NOMESSAGES: what the decoder returns for a bad checksum

	// ---- 0x44FB0F: a frame's contents into the engine's block ----

	const DWORD kDecodeSite = 0x0044FB0Fu;    // cmp byte ptr [ebp+0],4 / jne: both branches, to 0x44FB4F
	DWORD g_decodeDone = 0x0044FB4Fu;
	DWORD g_decodeFailed = 0x0044FAFDu;       // returns DPERR_NOMESSAGES, as for a bad checksum

	int __stdcall DecodeFrame(const BYTE* frame, DWORD length, BYTE* block)
	{
		// Loaded once by 0x4D1670's code, which then sets the flag. The network's frames use it, the
		// archives' files do not (0x4D1810 / 0x4D1800 around the engine's own call).
		const bool haveDictionary = *reinterpret_cast<const int*>(0x00526FF8u) != 0;
		const BYTE* const dictionary = reinterpret_cast<const BYTE*>(0x0051FFD0u);
		const int size = NetFrame::Decode(frame[0], block, NetFrame::kUnpackedSize, frame + 3, length,
			haveDictionary ? dictionary : nullptr);
		if (size < 0)
			LogDrop(kFrame);
		return size;
	}

	// EBX = the decoder, its block at +0 and the contents' length at +0Ch; EBP = the frame; EDX = its
	// length less the header. EAX, ECX and EDX are dead at both exits.
	__declspec(naked) void DecodeStub()
	{
		__asm
		{
			push dword ptr [ebx]
			push edx
			push ebp
			call DecodeFrame
			test eax, eax
			js   failed
			mov  [ebx + 0x0C], eax
			jmp  dword ptr [g_decodeDone]
		failed:
			jmp  dword ptr [g_decodeFailed]
		}
	}

	// ---- 0x463939 and 0x463B33: the two walks over a frame's messages ----

	// The first counts them, the second queues them. A length of 0 (codes 0x04 and 0x2B, which have
	// none in the table and no sender, or a unit update that says so) leaves the first on the same message for ever, and has the
	// second queue it until the queue is full. A unit update that says 1 or 2 is shorter than the field
	// it says it in. Both end there, as they do on an unknown code.
	const DWORD kCountSite = 0x00463939u;     // and eax,0FFFFh
	DWORD g_countOn = 0x0046393Eu;
	DWORD g_countEnd = 0x00463949u;
	const DWORD kQueueSite = 0x00463B33u;     // mov edx,eax / and edx,0FFFFh
	DWORD g_queueOn = 0x00463B3Bu;
	DWORD g_queueEnd = 0x00463B91u;

	// EAX = the message's length, ESI = the message.
	__declspec(naked) void CountStub()
	{
		__asm
		{
			and  eax, 0x0000FFFF
			jz   stop
			cmp  eax, 3
			jae  good
			cmp  byte ptr [esi], 0x2C
			je   stop
		good:
			jmp  dword ptr [g_countOn]
		stop:
			jmp  dword ptr [g_countEnd]
		}
	}

	// The same; the length goes on in EDX.
	__declspec(naked) void QueueStub()
	{
		__asm
		{
			mov  edx, eax
			and  edx, 0x0000FFFF
			jz   stop
			cmp  edx, 3
			jae  good
			cmp  byte ptr [esi], 0x2C
			je   stop
		good:
			jmp  dword ptr [g_queueOn]
		stop:
			jmp  dword ptr [g_queueEnd]
		}
	}

	// ---- 0x46354F: a message into the caller's buffer ----

	const DWORD kCopySite = 0x0046354Fu;      // mov edi,[esp+28h] / mov eax,ecx
	DWORD g_copyOn = 0x00463555u;
	DWORD g_copyReturn = 0x00463569u;         // pops the registers and returns EAX

	// ECX = EDX = the message's length, ESI = the message, [esp+28h] = the buffer, [esp+2Ch] = a pointer
	// to its size. The message is already off the queue, so the next call goes on with the one after it.
	__declspec(naked) void CopyStub()
	{
		__asm
		{
			mov  edi, [esp + 0x2C]
			cmp  edx, [edi]
			ja   tooLong
			mov  edi, [esp + 0x28]
			mov  eax, ecx
			jmp  dword ptr [g_copyOn]
		tooLong:
			push kLongMessage
			call LogDrop
			mov  eax, kNoMessages
			jmp  dword ptr [g_copyReturn]
		}
	}

	// ---- 0x453520 and 0x4535B1: the calls that take the next message ----

	const DWORD kReceiveCall = 0x00453520u;       // from the engine's queue
	const DWORD kReceiveTarget = 0x00462F30u;
	const DWORD kDirectCall = 0x004535B1u;        // from DirectPlay, when the queue is off (0x506DBC)
	const DWORD kDirectTarget = 0x004C9840u;

	// True when the message is as long as its handler reads.
	bool Accept(const HAPINETStruct* net, const BYTE* message, DWORD length)
	{
		if (!NetFuzz::GuardsOn()) return true;
		// 0 is DirectPlay itself (DPID_SYSMSG), the test the dispatcher makes at 0x453EC1.
		const bool good = net->fromDpid == 0 ?
			NetFrame::SystemMessageLongEnough(message, length) :
			NetFrame::PlayerMessageLongEnough(message, length, PacketSizeTable);
		if (!good)
			LogDrop(kShortMessage);
		return good;
	}

	// __thiscall in the engine: `self` in ECX, three arguments, popped by the callee.
	typedef DWORD (__fastcall* ReceiveFn)(void* self, int, HAPINETStruct* net, BYTE* buffer, DWORD* size);

	DWORD __fastcall ReceiveMessage(void* self, int, HAPINETStruct* net, BYTE* buffer, DWORD* size)
	{
		const DWORD capacity = *size;
		for (;;)
		{
			if (!NetFuzz::Pending(net, buffer, size))
			{
#if UNIT_SYNC_ENABLE
				const DWORD result = UnitSyncPace::Receive(self, net, buffer, size);
#else
				const DWORD result = reinterpret_cast<ReceiveFn>(kReceiveTarget)(self, 0, net, buffer, size);
#endif
				if (result != 0) return result;
				NetFuzz::OnMessage(net, buffer, *size);
			}
			if (Accept(net, buffer, *size)) return 0;
			*size = capacity;
		}
	}

	typedef DWORD (__stdcall* DirectFn)(HAPINETStruct* net, BYTE* buffer, DWORD* size);

	DWORD __stdcall ReceiveDirect(HAPINETStruct* net, BYTE* buffer, DWORD* size)
	{
		const DWORD capacity = *size;
		DWORD result;
		while ((result = reinterpret_cast<DirectFn>(kDirectTarget)(net, buffer, size)) == 0 &&
			!Accept(net, buffer, *size))
			*size = capacity;
		return result;
	}

	// ---- 0x453D99: the dispatcher, after each message is taken ----

	const DWORD kMessageSite = 0x00453D99u;   // test eax,eax / mov [esp+0F0h],eax
	DWORD g_messageOn = 0x00453DA2u;

	// The dispatcher reads the buffer's address once, at 0x453D8A, before it takes any message. With the
	// queue off, taking one longer than the buffer moves it (0x4535EE) and succeeds, so read it again.
	__declspec(naked) void MessageStub()
	{
		__asm
		{
			mov  ecx, ds:[0x00511DE8]
			mov  ecx, [ecx + 0x2A38]
			mov  [esp + 0x10], ecx
			mov  [esp + 0xF0], eax
			test eax, eax
			jmp  dword ptr [g_messageOn]
		}
	}

	// ---- 0x4C9C69: a game found, for the multiplayer browser's list ----

	const DWORD kGameSite = 0x004C9C69u;      // after the callback's time-out test, before its first push
	const int kGameRows = 0x690 / sizeof(GameListRow);      // the block allocated at 0x443CF7

	// DPSESSIONDESC2 of dplay.h, as far as the list uses it.
	struct FoundGame
	{
		DWORD size, flags;
		GUID instance, application;
		DWORD maxPlayers, currentPlayers;
		const char* name;
		const char* password;
		DWORD reserved[2];
		DWORD user[4];
	};
	static_assert(sizeof(FoundGame) == 0x50, "DPSESSIONDESC2's size");

	void __stdcall ListGame(const FoundGame* game, HAPINETStruct* net)
	{
		if (net->GameCount < 0 || net->GameCount >= kGameRows)
		{
			LogDrop(kGame);
			return;
		}
		GameListRow& row = net->GameList[net->GameCount];
		NetFrame::StoreGameName(row.Name, game->name);
		for (int i = 0; i < 4; ++i)
			row.User[i] = game->user[i];
		row.Instance = game->instance;
		row.MaxPlayers = game->maxPlayers;
		++net->GameCount;
	}

	// The callback's arguments are still where the caller put them: the game at [esp+4], the context at
	// [esp+10h]. Returns 1, to go on looking, as the engine does.
	__declspec(naked) void GameStub()
	{
		__asm
		{
			push dword ptr [esp + 0x10]
			push dword ptr [esp + 0x08]
			call ListGame
			mov  eax, 1
			ret  0x10
		}
	}

	// ---- Install ----

	// The code each part relies on. One that differs is left as it is, with the others in place.
	const StockRange kDecodeCode[] = {
		{ 0x0044F720u, 0x015u, 0x6405522Fu, "the frames' block" },
		{ 0x0044FA91u, 0x128u, 0x64042B65u, "the frames' decoder" },
		{ 0x004D1480u, 0x1EDu, 0x34122EF1u, "the unpacker" },
	};
	const StockRange kWalkCode[] = {
		{ 0x004638DBu, 0x076u, 0x0CEA9152u, "the count of a frame's messages" },
		{ 0x00463ABBu, 0x0E5u, 0x22920129u, "the queueing of a frame's messages" },
	};
	const StockRange kCopyCode[] = { { 0x0046354Du, 0x026u, 0x8794ACAAu, "the copy of a message" } };
	const StockRange kReceiveCode[] = { { 0x00453503u, 0x136u, 0xC986285Fu, "the calls that take a message" } };
	const StockRange kMessageCode[] = {
		{ 0x00453D85u, 0x00Fu, 0x5127A102u, "the dispatcher's pointer" },
		{ 0x00453D99u, 0x00Fu, 0x2476626Bu, "the dispatcher after a message is taken" },
	};
	const StockRange kGameCode[] = {
		{ 0x00443CF7u, 0x028u, 0xFAF93C83u, "the list of games' block" },
		{ 0x004C9C50u, 0x0BFu, 0x6C06907Cu, "the callback for a game found" },
	};

	std::unique_ptr<SingleHook> g_decodeHook, g_countHook, g_queueHook, g_copyHook, g_receiveHook, g_directHook,
		g_messageHook, g_gameHook;
	BYTE g_receiveRel[4], g_directRel[4];
	bool g_installed = false;

	template <size_t N>
	bool IsStock(const StockRange (&code)[N])
	{
		const StockRange* const changed = FirstNotStock(code, N);
		if (changed)
			IDDrawSurface::OutptFmtTxt("[NetTransportGuard] not guarding %s: 0x%08X is not the stock code",
				changed->what, changed->at);
		return !changed;
	}
}

namespace NetTransportGuard
{
	void Install()
	{
		if (g_installed)
			return;
		g_installed = true;

		int placed = 0;
		const bool guards = NetFuzz::GuardsOn();
		placed += guards && IsStock(kDecodeCode) && StockCode::Jump(g_decodeHook, kDecodeSite, 6, &DecodeStub);
		placed += guards && IsStock(kWalkCode) && StockCode::Jump(g_countHook, kCountSite, 5, &CountStub) &&
			StockCode::Jump(g_queueHook, kQueueSite, 8, &QueueStub);
		placed += guards && IsStock(kCopyCode) && StockCode::Jump(g_copyHook, kCopySite, 6, &CopyStub);
		placed += IsStock(kReceiveCode) &&
			StockCode::Redirect(g_receiveHook, g_receiveRel, kReceiveCall, &ReceiveMessage) &&
			StockCode::Redirect(g_directHook, g_directRel, kDirectCall, &ReceiveDirect);
		placed += guards && IsStock(kMessageCode) && StockCode::Jump(g_messageHook, kMessageSite, 9, &MessageStub);
		placed += guards && IsStock(kGameCode) && StockCode::Jump(g_gameHook, kGameSite, 7, &GameStub);
		IDDrawSurface::OutptFmtTxt("[NetTransportGuard] installed %d of 6", placed);
	}

	void Shutdown()
	{
		g_gameHook.reset();
		g_messageHook.reset();
		g_directHook.reset();
		g_receiveHook.reset();
		g_copyHook.reset();
		g_queueHook.reset();
		g_countHook.reset();
		g_decodeHook.reset();
		g_installed = false;
	}
}
