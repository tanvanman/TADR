#pragma once

#include "AlliedCursorProtocol.h"
#include <array>
#include <cstring>

namespace AlliedCursorTransport
{
    // Native TA / legacy recorder full packet: stored marker + checksum,
    // unsequenced frame -1, and one unchanged CHAT05 cursor subpacket.
    using WirePacket = std::array<unsigned char, 7 + sizeof(AlliedCursorProtocol::Packet)>;
    inline WirePacket Encode(const AlliedCursorProtocol::Packet& packet)
    {
        WirePacket wire = {};
        wire[0] = 3;
        wire[3] = wire[4] = wire[5] = wire[6] = 0xff;
        std::memcpy(wire.data() + 7, &packet, sizeof(packet));
        unsigned short checksum = 0;
        // Preserve the native condenser's historic final-three-byte exclusion.
        for (std::size_t index = 3; index + 3 < wire.size(); ++index)
        {
            wire[index] ^= static_cast<unsigned char>(index);
            checksum = static_cast<unsigned short>(checksum + wire[index]);
        }
        wire[1] = static_cast<unsigned char>(checksum);
        wire[2] = static_cast<unsigned char>(checksum >> 8);
        return wire;
    }

    // A mismatched native layout fails closed for the entire cursor feature.
    bool Install();
    // Best effort only: never joins TA's sequenced game-packet send queue and
    // never requests guaranteed delivery. Still passes through the TA-owned
    // DirectPlay interface, including the recorder's normal Send parser/lock.
    bool Send(unsigned from, unsigned to, const AlliedCursorProtocol::Packet& packet);
}
