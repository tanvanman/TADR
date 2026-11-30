#include "config.h"
#include "AlliedCursorTransport.h"

#if ALLIED_CURSORS_ENABLE
#include "oddraw.h"
#include "tamem.h"
#include "tafunctions.h"
#include "iddrawsurface.h"
#include "ChatHijackIds.h"
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace
{
    constexpr std::uintptr_t kNativeSend = 0x004C97B0u;
    // Complete native HAPINET_sendpacket in Escalation's executable. This
    // confirms the named +4C5 interface and COM Send +68 call, without changing
    // the global guaranteed-packet flag or patching any executable bytes.
    const unsigned char kNativeSendBytes[] = {
        0x68,0xE8,0xB0,0x50,0x00,0xE8,0x86,0xFF,0xFF,0xFF,0x8B,0x4C,0x24,0x08,0x83,0xC4,
        0x04,0xB8,0xAA,0x00,0x77,0x88,0x8B,0x89,0xC5,0x04,0x00,0x00,0x85,0xC9,0x74,0x2A,
        0x8B,0x44,0x24,0x14,0x56,0x8B,0x35,0x80,0xA7,0x50,0x00,0x50,0x8B,0x44,0x24,0x18,
        0x8B,0x11,0x50,0x33,0xC0,0x85,0xF6,0x0F,0x95,0xC0,0x50,0x8B,0x44,0x24,0x1C,0x50,
        0x8B,0x44,0x24,0x1C,0x50,0x51,0xFF,0x52,0x68,0x5E,0xC2,0x14,0x00
    };
    static_assert(offsetof(HAPINETStruct, directPlayInterface) == 0x4C5, "Native DirectPlay interface moved");
    static_assert(offsetof(TAdynmemStruct, hapinet) == 0x14, "Native HAPINET context moved");
    static_assert(sizeof(AlliedCursorTransport::WirePacket) == 72, "Native cursor packet size changed");

    // The documented IDirectPlay2/3 COM prefix, also declared by the legacy
    // recorder (DPlay.pas). Use the interface already owned by TA: it is the
    // recorder's proxy when installed, never that proxy's private system dp3.
    struct DirectPlay;
    struct DirectPlayVTable
    {
        void* queryInterface;
        unsigned long (WINAPI* addRef)(DirectPlay*);
        unsigned long (WINAPI* release)(DirectPlay*);
        void* methodsBeforeSend[23];
        HRESULT (WINAPI* send)(DirectPlay*, unsigned, unsigned, unsigned, const void*, unsigned);
    };
    struct DirectPlay { DirectPlayVTable* methods; };
    static_assert(offsetof(DirectPlayVTable, send) == 26 * sizeof(void*), "DirectPlay Send slot changed");
#if defined(_M_IX86)
    static_assert(offsetof(DirectPlayVTable, send) == 0x68, "Native x86 DirectPlay Send moved");
#endif
    std::atomic<bool> g_checked(false), g_ready(false);
    std::atomic<unsigned> g_slowLogAt(0);

    void Disable(const char* reason)
    {
        if (g_ready.exchange(false))
            IDDrawSurface::OutptFmtTxt("[AlliedCursorTransport] disabled: %s", reason);
    }
    bool NativeSignatureMatches()
    {
        __try
        {
            return std::memcmp(reinterpret_cast<const void*>(kNativeSend),
                kNativeSendBytes, sizeof(kNativeSendBytes)) == 0;
        }
        __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }
    bool Acquire(unsigned from, unsigned to, DirectPlay*& object)
    {
        // No C++ objects needing stack unwinding in this SEH envelope.
        __try
        {
            TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
            if (!ta || !DataShare || DataShare->TAProgress != TAInGame || DataShare->PlayingDemo
                || !from || !to || from == to) return false;
            const int local = ta->LocalHumanPlayer_PlayerID;
            if (local < 0 || local >= 10) return false;
            const PlayerStruct& me = ta->Players[local];
            if (!me.PlayerActive || me.My_PlayerType != Player_LocalHuman || !me.PlayerInfo
                || (me.PlayerInfo->PropertyMask & WATCH) || static_cast<unsigned>(me.DirectPlayID) != from)
                return false;
            bool authorized = false;
            for (int slot = 0; slot < 10; ++slot)
            {
                const PlayerStruct& peer = ta->Players[slot];
                if (slot != local && peer.PlayerActive && peer.PlayerInfo
                    && !(peer.PlayerInfo->PropertyMask & WATCH)
                    && static_cast<unsigned>(peer.DirectPlayID) == to
                    && GetInferredPlayerType(&ta->Players[slot]) == Player_RemoteHuman
                    && me.AllyFlagAry[slot] && peer.AllyFlagAry[local]) authorized = true;
            }
            if (!authorized || !ta->hapinet.directPlayInterface) return false;
            DirectPlay* candidate = static_cast<DirectPlay*>(ta->hapinet.directPlayInterface);
            if (!candidate->methods || !candidate->methods->addRef
                || !candidate->methods->release || !candidate->methods->send)
            {
                Disable("invalid DirectPlay interface");
                return false;
            }
            candidate->methods->addRef(candidate);
            object = candidate;
            return true;
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            Disable("DirectPlay acquisition failed");
            return false;
        }
    }
    bool SendAndRelease(DirectPlay* object, unsigned from, unsigned to, const void* wire, unsigned length)
    {
        HRESULT result = E_FAIL;
        bool fault = false;
        const unsigned started = GetTickCount();
        __try
        {
            // IDirectPlay3 Send default flags=0 are non-guaranteed. There is no
            // supported priority/async flag here; do not use legacy TRYONCE or
            // QueryInterface to a system DP4 interface that bypasses recording.
            result = object->methods->send(object, from, to, 0, wire, length);
        }
        __except (EXCEPTION_EXECUTE_HANDLER) { fault = true; }
        __try { object->methods->release(object); }
        __except (EXCEPTION_EXECUTE_HANDLER) { fault = true; }
        if (fault) Disable("DirectPlay Send/Release failed");
        const unsigned now = GetTickCount();
        unsigned previous = g_slowLogAt.load();
        if (now - started > 25 && now - previous >= 10000
            && g_slowLogAt.compare_exchange_strong(previous, now))
            IDDrawSurface::OutptFmtTxt("[AlliedCursorTransport] slow recorder/provider Send: %ums", now - started);
        // Ordinary provider errors drop this cursor update. No reliable retry,
        // no fallback through HAPI_SendBuf and no retained stale packet queue.
        return !fault && SUCCEEDED(result);
    }
}

namespace AlliedCursorTransport
{
    bool Install()
    {
        if (g_checked.exchange(true)) return g_ready.load();
        if (!NativeSignatureMatches())
        {
            IDDrawSurface::OutptTxt("[AlliedCursorTransport] native Send signature mismatch; cursor sharing disabled");
            return false;
        }
        g_ready = true;
        IDDrawSurface::OutptTxt("[AlliedCursorTransport] best-effort unsequenced Send flags=0; recorder interface retained");
        return true;
    }
    bool Send(unsigned from, unsigned to, const AlliedCursorProtocol::Packet& packet)
    {
        if (!g_ready || !AlliedCursorProtocol::Envelope(packet, ChatHijackId::AlliedCursor)) return false;
        DirectPlay* object = nullptr;
        if (!Acquire(from, to, object)) return false;
        const WirePacket wire = Encode(packet);
        return SendAndRelease(object, from, to, wire.data(), static_cast<unsigned>(wire.size()));
    }
}
#else
namespace AlliedCursorTransport
{
    bool Install() { return false; }
    bool Send(unsigned, unsigned, const AlliedCursorProtocol::Packet&) { return false; }
}
#endif
