#pragma once

// Central registry of CHAT_05 hijack msgIds.
//
// TA's chat subpacket (opcode 0x05) carries 65 bytes: a 0x05 header byte,
// the chat text starting at +1, terminated by NUL. We hijack chat packets
// whose first text byte is NUL (i.e. empty chat) by treating the byte at
// +2 as a custom message-id; PacketChatRouter dispatches on it. The
// recorder/replayer treat such packets as opaque chat and round-trip them
// faithfully.
//
// Reserve a new id HERE before adding a hijacker, so collisions are caught
// at compile time rather than in production.
namespace ChatHijackId {

    // ---- 0x20..0x3F : integrity / extension --------------------------------
    constexpr unsigned char ChallengeResponse = 0x2b;  // ChallengeResponse.cpp
    constexpr unsigned char VoteReject        = 0x2c;  // VoteReject.cpp
    constexpr unsigned char TenPlayerReplayToggle = 0x2d;  // replayer funnel on/off
    constexpr unsigned char WeaponFiredExt        = 0x2e;  // WeaponFiredExt.cpp
    // 0x2f is spoken for by the parked UnitEstate work; check before reusing.
    constexpr unsigned char TakeClaim             = 0x30;  // TakeClaim.cpp
    constexpr unsigned char UnitIdentityDigest    = 0x31;  // UnitIdentity.cpp
    constexpr unsigned char ReplayEnd             = 0x32;  // TAF ordered replay completion fence
    constexpr unsigned char ExtraWeaponFired      = 0x33;  // WeaponFiredExt.cpp: a shot of a weapon past a unit's third

    // ---- 0x40..0x5F : reserved for gameplay extensions ---------------------
    constexpr unsigned char FactoryControl        = 0x40;  // FactoryControl.cpp
    constexpr unsigned char RepairHealthSync      = 0x41;  // RepairHealthSync.cpp
    constexpr unsigned char TransportCargoRelease = 0x42;  // TransportAnimations.cpp
    constexpr unsigned char CommanderInitialSync  = 0x43;  // CommanderInitialSync.cpp
    constexpr unsigned char LuaUnitMessage        = 0x44;  // LuaUnits.cpp: what a unit's Lua script tells its copies and other units
    // ---- 0x60..0x7F : UI / HUD notifications -------------------------------
    constexpr unsigned char AlliedBuildQueue = 0x60;  // AlliedBuildQueueSync.cpp
    constexpr unsigned char TransportPose    = 0x61;  // TransportAnimations.cpp
    // ---- 0x80..0xFF : reserved for future use ------------------------------
}
