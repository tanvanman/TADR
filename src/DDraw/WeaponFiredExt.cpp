#include "WeaponFiredExt.h"
#include "config.h"
#include "ChatHijackIds.h"
#include "ExtraWeapons.h"
#include "iddrawsurface.h"
#include "PacketChatRouter.h"
#include "WeaponIdOverflow.h"
#include "tamem.h"
#include "tafunctions.h"
#include "hook/hook.h"

#include <cstring>

namespace {

// ---- thread-local context shared between WeaponFiredExt receive handler ----
// ---- and the ReceiveWeaponFired byte-read hook ----------------------------

// When non-zero, an overflow id is "in flight": the next ReceiveWeaponFired
// byte-read at packet+0x19 (engine path 0x49D27B) is replaced with this id
// via EDX-substitution. Cleared after each invocation. Only set when WE
// drive ReceiveWeaponFired ourselves from the WeaponFiredExt handler.
thread_local uint16_t t_pendingFullId = 0;

// Re-entrance guard for the HAPI_BroadcastMessage hook — when WE call the
// function from inside the hook (to broadcast the extended packet), the
// hook must not recursively interpret it.
thread_local bool t_inBroadcastHook = false;

#if EXTRA_WEAPONS_ENABLE
unsigned g_extraSent, g_extraDropped, g_extraReceived, g_extraRefused, g_stones;   // WeaponFiredExt::ExtraShots()
#endif

// ---- hook objects ----------------------------------------------------------

InlineSingleHook* g_broadcastHook   = nullptr;
InlineSingleHook* g_receiveEdxHook  = nullptr;

// ---- helpers ---------------------------------------------------------------

bool IsWeaponFiredExtMessage(const WeaponFiredExtMessage& m, unsigned char msgId = ChatHijackId::WeaponFiredExt)
{
    return m.chatByte == 0x05
        && m.nullText == 0x00
        && (unsigned char)m.msgId == msgId
        && m.size     == sizeof(WeaponFiredExtMessage);
}

// Look up the firing weapon from a 0x0D packet payload. shooterIdx is the
// UnitInGameIndex at +0x21; weaponSlot at +0x23 selects which of the unit's
// UnitWeapons fired (three, or with EXTRA_WEAPONS_ENABLE up to sixteen). Returns
// nullptr if any lookup fails.
WeaponStruct* WeaponFromPacket0D(const uint8_t* buf)
{
    const uint16_t shooterIdx = *(const uint16_t*)(buf + 0x21);
#if EXTRA_WEAPONS_ENABLE
    const uint8_t  weaponSlot = buf[0x23];      // 0 to 15: ExtraWeapons' fire code writes the slot's number
#else
    const uint8_t  weaponSlot = (uint8_t)(buf[0x23] & 0x03);
#endif
    if (shooterIdx == 0) return nullptr;

    TAdynmemStruct* taPtr = *(TAdynmemStruct**)0x00511de8;
    if (!taPtr || !taPtr->BeginUnitsArray_p) return nullptr;
    // A map's weapon has no shooter: its senders 0x499BA0 and 0x49DF10 leave the field unset.
    if (shooterIdx >= taPtr->UnitArraySlots) return nullptr;

    UnitStruct* shooter = (UnitStruct*)((char*)taPtr->BeginUnitsArray_p
                                        + (size_t)shooterIdx * sizeof(UnitStruct));
#if EXTRA_WEAPONS_ENABLE
    if (weaponSlot >= 3)
    {
        // Past the third, the slot is ExtraWeapons'; null past the unit's own count, and for a
        // record that holds no unit. Asked before the test below, which a building fails: its
        // record begins with a null pointer (docs/engine-map/tadr-mismatches.md).
        const UnitWeaponSlot* slot = ExtraWeapons::Slot(shooter, weaponSlot);
        return slot ? slot->Weapon : nullptr;
    }
#endif
    if (!shooter || shooter->IsUnit == 0) return nullptr;

    return shooter->WeaponSlots[weaponSlot].Weapon;
}

// ---- send-side: HAPI_BroadcastMessage entry hook ---------------------------

// Patch site at 0x451DF0 (6 bytes — function prologue):
//   53           PUSH EBX
//   55           PUSH EBP
//   8B 6C 24 0C  MOV  EBP, dword ptr [ESP + 0x0C]
// Total 6 bytes. INLINE_5BYTESLAGGERJMP re-executes them after our router.
//
// At hook entry ESP points at the caller's frame:
//   pBuf->Esp + 0x00 = retaddr
//   pBuf->Esp + 0x04 = arg0 (fromPID)
//   pBuf->Esp + 0x08 = arg1 (buffer)
//   pBuf->Esp + 0x0C = arg2 (size)
//
// Behaviour:
//   * Re-entrance guard ON              -> pass through (we are emitting an ext packet)
//   * Not a WEAPON_FIRED_0D packet      -> pass through
//   * A stone of the map's meteors       -> pass through (EXTRA_WEAPONS_ENABLE)
//   * Firing weapon resolves to id<256  -> pass through (legacy 0x0D unchanged)
//   * Firing weapon resolves to id>=256 -> emit WeaponFiredExt instead, suppress original
//   * Slot number at +0x23 is 3 or more  -> emit ExtraWeaponFired instead, suppress original
//     (EXTRA_WEAPONS_ENABLE; whatever the weapon's id, which the message carries too)
constexpr DWORD kBroadcastHookAddr = 0x00451DF0u;
constexpr DWORD kBroadcastHookLen  = 6u;

#if EXTRA_WEAPONS_ENABLE
// Where the broadcasts of a map's weapon return to. Their senders, 0x49DF10 (a meteor shower's stones)
// and 0x499BA0 (which no code calls directly), fill the message up to the weapon's id at +0x19 and leave
// the rest as their stack was. For a stone that is a slot number of 0 and a random shooter from 0 to 255
// (bytes of the stone's angle, which 0x4B7123 saved there), so nothing in it may be taken for a shot's.
constexpr DWORD kStoneSentRet     = 0x0049DFFBu;
constexpr DWORD kMapWeaponSentRet = 0x00499C00u;
#endif

// Naked epilogue used to short-circuit HAPI_BroadcastMessage when we have
// suppressed it. EAX = 0 (success), pops 12 bytes of __stdcall args.
__declspec(naked) static void __stdcall BroadcastSuppressEpilogue()
{
    __asm
    {
        xor eax, eax
        ret 0x0C
    }
}

int __stdcall BroadcastEntryHook(PInlineX86StackBuffer pBuf)
{
    if (t_inBroadcastHook)
        return 0;

    DWORD* args = (DWORD*)pBuf->Esp;
    const int       fromPID = (int)args[1];
    const uint8_t*  buffer  = (const uint8_t*)args[2];
    const int       size    = (int)args[3];

    if (size != 0x24 || !buffer || buffer[0] != 0x0D)
        return 0;

#if EXTRA_WEAPONS_ENABLE
    if (args[0] == kStoneSentRet || args[0] == kMapWeaponSentRet)
    {
        ++g_stones;
        return 0;
    }
#endif
    WeaponStruct* w = WeaponFromPacket0D(buffer);
#if EXTRA_WEAPONS_ENABLE
    // A slot number past 2 never leaves as a 0x0D: a game without ExtraWeapons would take it
    // for an offset into the unit.
    const bool extraSlot = buffer[0x23] >= 3;
    if (extraSlot && (!w || WeaponIdOverflow::GetId(w) < 0))
    {
        if (g_extraDropped++ < 4)
            IDDrawSurface::OutptFmtTxt("[WeaponFiredExt] a shot of weapon %u of unit %u was not sent: weapon record %p, id %d",
                buffer[0x23] + 1u, *(const uint16_t*)(buffer + 0x21), w, w ? WeaponIdOverflow::GetId(w) : -1);
        pBuf->rtnAddr_Pvoid = (LPVOID)&BroadcastSuppressEpilogue;
        return X86STRACKBUFFERCHANGE;
    }
#else
    const bool extraSlot = false;
#endif
    if (!w)
        return 0;
    const int fullId = WeaponIdOverflow::GetId(w);
    if (!extraSlot && (fullId < 0 || fullId < WeaponIdOverflow::kBaseCapacity))
        return 0;  // base-array weapon — let legacy 0x0D broadcast as normal

    // Build extended packet and broadcast it. Re-entrance flag prevents the
    // recursive HAPI_BroadcastMessage call from being re-interpreted.
    WeaponFiredExtMessage ext;
    std::memset(&ext, 0, sizeof(ext));
    ext.chatByte     = 0x05;
    ext.nullText     = 0x00;
    ext.msgId        = (char)(extraSlot ? ChatHijackId::ExtraWeaponFired : ChatHijackId::WeaponFiredExt);
    ext.size         = sizeof(ext);
    ext.fullWeaponId = (uint16_t)fullId;
    std::memcpy(ext.packet0D, buffer, sizeof(ext.packet0D));

    t_inBroadcastHook = true;
    HAPI_BroadcastMessage(fromPID, (const char*)&ext, sizeof(ext));
    t_inBroadcastHook = false;
#if EXTRA_WEAPONS_ENABLE
    g_extraSent += extraSlot;
#endif

    // Suppress the original 0x0D broadcast — redirect to a stub that
    // returns 0 with __stdcall arg cleanup.
    pBuf->rtnAddr_Pvoid = (LPVOID)&BroadcastSuppressEpilogue;
    return X86STRACKBUFFERCHANGE;
}

// ---- receive-side: WeaponFiredExt handler ----------------------------------

// Engine entry — same address ReceiveWeaponFired is hooked at downstream.
typedef void (__stdcall *_ReceiveWeaponFired)(int pPlayerInfo, const void* pPacketData);
static const _ReceiveWeaponFired kReceiveWeaponFired = (_ReceiveWeaponFired)0x0049D270u;

void HandleWeaponFiredExt(unsigned /*fromDpid*/, const void* buf)
{
    const WeaponFiredExtMessage* m = (const WeaponFiredExtMessage*)buf;
    if (!m || !IsWeaponFiredExtMessage(*m))
        return;

    // Stage the full id so the byte-read hook in ReceiveWeaponFired (below)
    // synthesizes EDX to point at our overflow slot instead of trusting the
    // legacy byte at packet0D[0x19].
    t_pendingFullId = m->fullWeaponId;

    // The engine's first arg (pPlayerInfo) is unused for the dispatch we
    // exercise here — pass 0; pPacketData is the embedded 36-byte payload.
    kReceiveWeaponFired(0, m->packet0D);

    t_pendingFullId = 0;
}

#if EXTRA_WEAPONS_ENABLE
// Whether a shot can be handed to the engine's receiver. It must be of a slot past the third, and of
// that slot's own weapon: the engine picks the kind of shot from the message's weapon and its speed
// and range from the slot's. It reads an id below 256 from the payload's own byte at +0x19, so that has
// to be the same. The engine takes a 0x0D only while a game is in play (state 6: its table
// at 0x512BC0, tested at 0x45473F), but the chat this one travels in at any time, and there is no unit
// array before a game or after it. The receiver goes by the numbers of the shooter and the target (+0x1F,
// 0 for none) as they are. UnitMessageGuard tests those of every shot at its entry, but stays out
// where that does not hold the stock bytes, so they are tested here too.
bool ShotFits(const uint8_t* packet0D, unsigned weaponId)
{
    TAdynmemStruct* const ta = *(TAdynmemStruct**)0x00511de8;
    if (!ta || ta->State_GUI_CallBack != 6 || !ta->Projectiles
        || *(const uint16_t*)(packet0D + 0x1F) >= ta->UnitArraySlots || packet0D[0x23] < 3
        || (weaponId < 256 && packet0D[0x19] != weaponId))
        return false;
    WeaponStruct* const w = WeaponFromPacket0D(packet0D);
    return w && WeaponIdOverflow::GetId(w) == static_cast<int>(weaponId);
}

// The same for a shot of a weapon past the third. Where ExtraWeapons is not installed no unit has such
// a slot, and the shot is refused.
void HandleExtraWeaponFired(unsigned /*fromDpid*/, const void* buf)
{
    const WeaponFiredExtMessage* m = (const WeaponFiredExtMessage*)buf;
    if (!m || !IsWeaponFiredExtMessage(*m, ChatHijackId::ExtraWeaponFired))
        return;
    if (!ShotFits(m->packet0D, m->fullWeaponId))
    {
        ++g_extraRefused;
        return;
    }
    // An id of 256 or more needs the read hook below, which only TDRAW_EXTENDED_WEAPON_IDS
    // installs; a smaller one is the byte the payload already carries at +0x19.
    t_pendingFullId = m->fullWeaponId;
    kReceiveWeaponFired(0, m->packet0D);
    t_pendingFullId = 0;
    ++g_extraReceived;
}
#endif

// ---- receive-side: ReceiveWeaponFired EDX substitution ---------------------

// Patch site at 0x49D27E (5 bytes). At entry to ReceiveWeaponFired:
//   0x49D27B  MOV DL, byte ptr [EAX + 0x19]   ; weaponTypeIdx = packet[+0x19]
//   0x49D27E  PUSH ESI                          \  these 5 bytes are our patch:
//   0x49D27F  PUSH EDI                           > LAGGERJMP re-executes them
//   0x49D280  LEA  ECX, [EDX + EDX*2]           /  after our router runs
//   0x49D283  SHL  ECX, 3                         (next instr after patch)
// Subsequent code computes EBP = g_TAMainStruct + EDX*0x115 + 0x2CF3
// (the slot pointer) using EDX. By rewriting EDX before the LEA chain runs
// we redirect EBP to our overflow slot — same trick as the LoadWeaponTdf
// hook, just substituting EDX rather than EAX.
//
// We only intervene when a WeaponFiredExt message is actively being
// dispatched (t_pendingFullId != 0). Legacy 0x0D packets are unaffected.
constexpr DWORD kReceiveEdxHookAddr = 0x0049D27Eu;
constexpr DWORD kReceiveEdxHookLen  = 5u;

int __stdcall ReceiveEdxHookProc(PInlineX86StackBuffer pBuf)
{
    if (t_pendingFullId == 0)
        return 0;  // legacy path — let engine read byte at packet+0x19 unchanged
    const uint16_t id = t_pendingFullId;
    if (id < WeaponIdOverflow::kBaseCapacity)
    {
        // Caller staged a low id but went through the extended path anyway.
        // Just write it into EDX so the engine's lookup is consistent.
        pBuf->Edx = id;
        return 0;
    }
    if (!WeaponIdOverflow::GetDef(id))
        return 0;  // overflow slot not populated — fall through, will likely no-op

    // Mirror the synthetic-EAX trick from WeaponIdOverflow's LoadWeaponTdf
    // hook. We need ((WeaponsTypedefArray + EDX*0x115) - g_overflowSlot) == 0.
    WeaponStruct* def = WeaponIdOverflow::GetDef(id);
    TAdynmemStruct* taPtr = *(TAdynmemStruct**)0x00511de8;
    if (!def || !taPtr)
        return 0;
    const ptrdiff_t deltaBytes =
        (const char*)def - (const char*)&taPtr->Weapons[0];
    pBuf->Edx = (DWORD)(deltaBytes / (ptrdiff_t)sizeof(WeaponStruct));
    return 0;
}

} // namespace

namespace WeaponFiredExt {

void Install()
{
    if (g_broadcastHook)
        return;
#if !TDRAW_EXTENDED_WEAPON_IDS
    // Hooked here for the first time in this mod's build: only over the bytes the comment
    // above the hook describes.
    static const BYTE kBroadcastEntry[kBroadcastHookLen] = { 0x53, 0x55, 0x8B, 0x6C, 0x24, 0x0C };
    if (std::memcmp((const void*)kBroadcastHookAddr, kBroadcastEntry, sizeof(kBroadcastEntry)) != 0)
    {
        IDDrawSurface::OutptFmtTxt("[WeaponFiredExt] not installed: 0x%08X does not hold the stock bytes", kBroadcastHookAddr);
        return;
    }
#endif
    g_broadcastHook = new InlineSingleHook(
        kBroadcastHookAddr, kBroadcastHookLen,
        INLINE_5BYTESLAGGERJMP,
        (InlineX86HookRouter)BroadcastEntryHook);
#if TDRAW_EXTENDED_WEAPON_IDS
    g_receiveEdxHook = new InlineSingleHook(
        kReceiveEdxHookAddr, kReceiveEdxHookLen,
        INLINE_5BYTESLAGGERJMP,
        (InlineX86HookRouter)ReceiveEdxHookProc);
    PacketChatRouter::GetInstance()->RegisterHandler(
        ChatHijackId::WeaponFiredExt, HandleWeaponFiredExt, /*fireInDemo=*/true);
#endif
#if EXTRA_WEAPONS_ENABLE
    PacketChatRouter::GetInstance()->RegisterHandler(
        ChatHijackId::ExtraWeaponFired, HandleExtraWeaponFired, /*fireInDemo=*/true,
        /*fireForWatchers=*/true);   // a watcher's game plays a 0x0D too
#endif
}

bool Installed() { return g_broadcastHook != nullptr; }

#if EXTRA_WEAPONS_ENABLE
void ExtraShots(unsigned* sent, unsigned* dropped, unsigned* received, unsigned* refused, unsigned* stones)
{
    *stones = g_stones;
    *refused = g_extraRefused;
    *sent = g_extraSent;
    *dropped = g_extraDropped;
    *received = g_extraReceived;
}

#ifdef TADR_DEBUG_PIPE
bool SendShot(unsigned shooter, unsigned target, unsigned slot, unsigned weaponId, unsigned payloadId)
{
    TAdynmemStruct* const ta = *(TAdynmemStruct**)0x00511de8;
    if (!ta || (unsigned)ta->LocalHumanPlayer_PlayerID >= 10)
        return false;
    WeaponFiredExtMessage ext;
    std::memset(&ext, 0, sizeof(ext));
    ext.chatByte     = 0x05;
    ext.msgId        = (char)ChatHijackId::ExtraWeaponFired;
    ext.size         = sizeof(ext);
    ext.fullWeaponId = (uint16_t)weaponId;
    ext.packet0D[0]    = 0x0D;
    ext.packet0D[0x19] = (uint8_t)payloadId;
    *(uint16_t*)(ext.packet0D + 0x1F) = (uint16_t)target;
    *(uint16_t*)(ext.packet0D + 0x21) = (uint16_t)shooter;
    ext.packet0D[0x23] = (uint8_t)slot;
    return HAPI_BroadcastMessage(ta->Players[ta->LocalHumanPlayer_PlayerID].DirectPlayID, (const char*)&ext, sizeof(ext)) != 0;
}
#endif
#endif

WeaponStruct* PendingWeapon()
{
    return t_pendingFullId != 0 ? WeaponIdOverflow::GetDef(t_pendingFullId) : nullptr;
}

void Shutdown()
{
    delete g_broadcastHook;
    g_broadcastHook = nullptr;
    delete g_receiveEdxHook;
    g_receiveEdxHook = nullptr;
}

} // namespace WeaponFiredExt
