#pragma once

#include <cstddef>
#include <cstdint>

#include "config.h"

struct WeaponStruct;

// Extended weapon-fired packet for IDs >= 256.
//
// TA's WEAPON_FIRED_0D packet carries the weapon ID as a single byte at
// payload offset +0x19, capping the protocol at 256 weapons. Rather than
// resize that packet (which would break the recorder/replayer round-trip),
// we hijack a CHAT_05 envelope and stuff the 36-byte 0x0D payload plus the
// full uint16 ID into it. See PacketChatRouter.h for the empty-chat
// dispatch convention and ChatHijackIds.h for the central msgId registry.
//
// Recorder/replayer behaviour: this looks like a 65-byte chat with empty
// text — they store and round-trip it byte-for-byte without parsing fields.
//
// Wire compatibility: clients without tadr-ddraw treat this as an empty
// chat packet (no visible side effect). Cross-version games where a host
// uses overflow weapons against an older client cannot work: the older
// client will silently drop the fire event.

#pragma pack(1)
struct WeaponFiredExtMessage {
    char     chatByte;            // 0x05    — CHAT_05 envelope
    char     nullText;            // 0x00    — empty chat sentinel
    char     msgId;               // ChatHijackId::WeaponFiredExt (0x2e)
    int16_t  size;                // sizeof(WeaponFiredExtMessage) = 65
    uint16_t fullWeaponId;        // 16-bit weapon id (the value byte +0x19 truncated)
    uint8_t  packet0D[36];        // verbatim WEAPON_FIRED_0D payload
                                  //   (byte +0x19 ignored on receive — fullWeaponId wins)
    char     pad[22];             // pad to 65 bytes
};
#pragma pack()
static_assert(sizeof(WeaponFiredExtMessage) == 65,
              "WeaponFiredExtMessage must be exactly 65 bytes (matches CHAT_05 size)");
// Byte 64 (the last byte of the 65-byte chat envelope) must remain zero so
// gpgnet4ta's TPacket sizer (tapacket/TPacket.cpp:286) does not trigger its
// "older recorder emitted long chat" fallback and over-read into the next
// subpacket. The fallback is `if (s[len-1] != 0) len = sz`. Our pad covers
// offsets 43..64 and is zero-init via memset, so this assert mainly guards
// against a future contributor shrinking the pad and adding a payload field
// that ends up at byte 64.
static_assert(offsetof(WeaponFiredExtMessage, pad) + sizeof(WeaponFiredExtMessage::pad) == 65,
              "pad must occupy through byte 64; byte 64 must remain zero-init");

// A second message of the same layout, ChatHijackId::ExtraWeaponFired (0x33), carries the shot of
// a weapon past a unit's third (EXTRA_WEAPONS_ENABLE, ExtraWeapons.h): its 0x0D payload has the
// slot's number, 3 to 15, in byte +0x23, where the engine's own packet only ever holds 0 to 2 and a
// game without ExtraWeapons would read past the unit. So that payload never travels as a 0x0D, and
// a client or a replay that does not know the id drops the shot.

namespace WeaponFiredExt {
    // Install send-side and receive-side hooks. Idempotent. With TDRAW_EXTENDED_WEAPON_IDS the
    // ids >= 256; with EXTRA_WEAPONS_ENABLE the slots past the third.
    void Install();

    // Whether the send-side hook is in place.
    bool Installed();

    // The weapon the message being handled names, while the engine's receiver 0x49D270 runs for it;
    // nullptr for a plain 0x0D and for an id without a definition, when the byte at +0x19 counts.
    WeaponStruct* PendingWeapon();

    // Tear down hooks.
    void Shutdown();

#if EXTRA_WEAPONS_ENABLE
    // How many shots of weapons past the third left this game as an ExtraWeaponFired message,
    // how many of them were held back (their weapon was not found), how many messages arrived and
    // were played, how many were refused for their numbers, and how many stones of the map's meteors
    // left as the engine's own message. For the debug pipe's `weapons` command.
    void ExtraShots(unsigned* sent, unsigned* dropped, unsigned* received, unsigned* refused, unsigned* stones);
#ifdef TADR_DEBUG_PIPE
    // Sends the other players an ExtraWeaponFired message with these numbers, right or wrong, from the
    // battle room too: how its receiver is tested (the debug pipe's `fake_shot`).
    // `payloadId` is the weapon's id in the engine's payload, a byte.
    bool SendShot(unsigned shooter, unsigned target, unsigned slot, unsigned weaponId, unsigned payloadId);
#endif
#endif
}
