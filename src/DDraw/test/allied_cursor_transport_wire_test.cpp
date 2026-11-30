#include "../AlliedCursorTransport.h"
#include "../ChatHijackIds.h"
#include "../TPacket.h"
#include <algorithm>
#include <cassert>
#include <cstring>
#include <iostream>
#include <random>

using AlliedCursorProtocol::Packet;
using AlliedCursorTransport::WirePacket;
using tapacket::bytestring;

// Independent transcription of native NetCondenser::SendPacket 0x44FC10.
// It starts with the unsequenced DWORD that PacketReceiver recognizes as -1.
static WirePacket NativeStoredPacket(const Packet& packet)
{
    WirePacket bytes = {};
    bytes[0] = 3;
    const std::int32_t sequence = -1;
    std::memcpy(bytes.data() + 3, &sequence, 4);
    std::memcpy(bytes.data() + 7, &packet, sizeof(packet));
    std::uint16_t sum = 0;
    for (unsigned index = 3; index < bytes.size() - 3; ++index)
    {
        bytes[index] ^= static_cast<unsigned char>(index);
        sum += bytes[index];
    }
    bytes[1] = static_cast<unsigned char>(sum);
    bytes[2] = static_cast<unsigned char>(sum >> 8);
    return bytes;
}

// Independent transcription of Server/packet.pas TPacket.Decrypt and
// SJCreateNew/GetRawData2: Pascal strings use one-based indexes. Validate the
// whole frame before stripping its seven-byte header, as the old recorder did.
// Express its unaligned word read bytewise for sanitizer-safe portable tests.
static bool LegacySJDecodeFrame(WirePacket wire, Packet& packet)
{
    if (wire[0] != 3) return false;
    const unsigned extracted = wire[1] | (unsigned(wire[2]) << 8);
    unsigned checksum = 0;
    for (unsigned pascalIndex = 4; pascalIndex <= wire.size() - 3; ++pascalIndex)
    {
        const unsigned index = pascalIndex - 1;
        checksum += wire[index];
        wire[index] ^= static_cast<unsigned char>(pascalIndex - 1);
    }
    if ((checksum & 0xffffu) != extracted) return false;
    for (unsigned index = 3; index <= 6; ++index) assert(wire[index] == 0xff);
    // Legacy Split2 has a fixed 65-byte size for CHAT05; there must be exactly
    // one subpacket, with no frame sequence left over to look like a command.
    assert(wire[7] == 5 && wire.size() - 7 == 65);
    std::memcpy(&packet, wire.data() + 7, sizeof(packet));
    return true;
}

static void Check(const Packet& packet)
{
    const WirePacket actual = AlliedCursorTransport::Encode(packet);
    assert(actual == NativeStoredPacket(packet));
    assert(actual.size() == 72 && actual[0] == 3);
    Packet decoded = {};
    assert(LegacySJDecodeFrame(actual, decoded));
    assert(std::memcmp(&decoded, &packet, sizeof(packet)) == 0);
    assert(AlliedCursorProtocol::Envelope(decoded, ChatHijackId::AlliedCursor));

    // Exercise the repository's real legacy-compatible packet encryption too,
    // rather than trusting only a fresh encode/decode pair written together.
    bytestring legacy(7, 0);
    legacy[0] = 3;
    std::fill(legacy.begin() + 3, legacy.end(), 0xff);
    legacy.append(reinterpret_cast<const std::uint8_t*>(&packet), sizeof(packet));
    const bytestring clear = legacy;
    tapacket::TPacket::encrypt(legacy);
    assert(legacy.size() == actual.size());
    assert(std::equal(legacy.begin(), legacy.end(), actual.begin()));
    assert(tapacket::TPacket::getExpectedSubPacketSize(
        reinterpret_cast<const std::uint8_t*>(&decoded), sizeof(decoded)) == sizeof(decoded));

    // Exercise the actual TPacket decoder as well. Its historical x86 word
    // read at ofs+1 is unaligned for an ordinary frame. The supported offset
    // parameter lets us pad the frame by one byte and align that read without
    // changing any checksum/XOR byte or suppressing undefined-behavior checks.
    bytestring padded(1, 0);
    padded.append(actual.data(), actual.size());
    assert(reinterpret_cast<std::uintptr_t>(padded.data() + 2) % alignof(std::uint16_t) == 0);
    std::uint16_t extracted = 0, calculated = 0;
    tapacket::TPacket::decrypt(padded, 1, extracted, calculated);
    assert(extracted == calculated);
    // Decrypt preserves the received checksum; the clear construction used 0.
    bytestring expected = clear;
    expected[1] = actual[1]; expected[2] = actual[2];
    assert(padded.substr(1) == expected);
    bytestring payload = padded.substr(8);
    bool error = true;
    const bytestring subpacket = tapacket::TPacket::split2(payload, false, error);
    assert(!error && payload.empty() && subpacket.size() == sizeof(packet));
    assert(std::memcmp(subpacket.data(), &packet, sizeof(packet)) == 0);
    const auto unpacked = tapacket::TPacket::unsmartpak(expected, true, true);
    assert(unpacked.size() == 1 && unpacked.front() == subpacket);

    // The legacy full-frame decoder rejects corruption in the checksummed
    // part. The three excluded tail bytes are validated by Envelope instead.
    WirePacket damaged = actual;
    damaged[20] ^= 1;
    assert(!LegacySJDecodeFrame(damaged, decoded));
    for (unsigned i = 0; i < 3; ++i)
    {
        damaged = actual;
        damaged[damaged.size() - 1 - i] ^= 1;
        assert(LegacySJDecodeFrame(damaged, decoded));
        assert(!AlliedCursorProtocol::Envelope(decoded, ChatHijackId::AlliedCursor));
    }
    // All three unencrypted tail bytes, especially CHAT05's terminal NUL, stay
    // unchanged. The inner session/sequence and cursor ID are never rewritten.
    for (unsigned i = 0; i < 3; ++i)
        assert(actual[actual.size() - 1 - i] == reinterpret_cast<const unsigned char*>(&packet)[sizeof(packet) - 1 - i]);
}

static void TestGoldenFrame()
{
    Packet packet = AlliedCursorProtocol::Make(ChatHijackId::AlliedCursor,
        AlliedCursorProtocol::Position, 0x12345678u);
    packet.sequence = 0x89abcdefu;
    packet.x = 0x1234u; packet.y = 0xabcdu; packet.z = 0x7fu;
    // Fixed native uncompressed/unsequenced frame, including checksum 0x0f2c.
    // A literal fixture catches a shared mistake in otherwise matching codecs.
    const WirePacket golden = {{
        0x03, 0x2c, 0x0f, 0xfc, 0xfb, 0xfa, 0xf9, 0x02, 0x08, 0x68, 0x4b, 0x0a,
        0x0f, 0x20, 0x30, 0x3e, 0x22, 0x22, 0x26, 0x26, 0x22, 0x22, 0x2e, 0x27,
        0x28, 0x29, 0x2a, 0x2b, 0x2c, 0x2d, 0x2e, 0x27, 0x19, 0x60, 0x60, 0x60,
        0x60, 0x60, 0x60, 0x17, 0x18, 0x19, 0x1a, 0x1a, 0x1e, 0x1e, 0x1a, 0x1f,
        0x00, 0x01, 0x02, 0x72, 0x76, 0x76, 0x72, 0x07, 0x08, 0x09, 0x0a, 0x0b,
        0x0c, 0x0a, 0x78, 0x3f, 0x40, 0x41, 0x42, 0x43, 0x44, 0x00, 0x00, 0x00,
    }};
    assert(AlliedCursorTransport::Encode(packet) == golden);
    Check(packet);
}

int main()
{
    using namespace AlliedCursorProtocol;
    TestGoldenFrame();
    Check(Make(ChatHijackId::AlliedCursor, Hello, 0x12345678));
    Packet ack = Make(ChatHijackId::AlliedCursor, HelloAck, 1);
    ack.echoSession = 0xffffffffu;
    Check(ack);
    Packet hidden = Make(ChatHijackId::AlliedCursor, Hidden, 2);
    hidden.sequence = 1;
    Check(hidden);
    Packet boundary = Make(ChatHijackId::AlliedCursor, Position, 0xffffffffu);
    boundary.sequence = 0xffffffffu;
    boundary.x = 0; boundary.y = 65535; boundary.z = 65535;
    Check(boundary);
    std::mt19937 random(0x61);
    for (int i = 0; i < 1000; ++i)
    {
        Packet packet = Make(ChatHijackId::AlliedCursor, Position, random() | 1u);
        packet.sequence = random() | 1u;
        packet.x = random() & 0xffffu;
        packet.y = random() & 0xffffu;
        packet.z = random() & 0xffffu;
        Check(packet);
    }
    // No native frame sequence is consumed: the outer header is always -1,
    // while the independent cursor sequence remains inside CHAT05.
    std::cout << "Best-effort cursor wire matches native and legacy recorder packets\n";
}
