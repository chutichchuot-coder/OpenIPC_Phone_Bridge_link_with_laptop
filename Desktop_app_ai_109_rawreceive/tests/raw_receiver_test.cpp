#include <bits/stdc++.h>

#define private public
#include "BridgeReceiver.hpp"
#undef private

#include <QCoreApplication>

namespace {
QByteArray rtp(const QByteArray& payload, quint16 sequence, bool marker,
               quint8 payloadType = 96, quint32 timestamp = 0) {
    QByteArray packet(12, '\0');
    auto* data = reinterpret_cast<uint8_t*>(packet.data());
    data[0] = 0x80;
    data[1] = static_cast<uint8_t>(payloadType | (marker ? 0x80 : 0));
    data[2] = static_cast<uint8_t>(sequence >> 8);
    data[3] = static_cast<uint8_t>(sequence & 0xff);
    data[4] = static_cast<uint8_t>(timestamp >> 24);
    data[5] = static_cast<uint8_t>(timestamp >> 16);
    data[6] = static_cast<uint8_t>(timestamp >> 8);
    data[7] = static_cast<uint8_t>(timestamp & 0xff);
    packet += payload;
    return packet;
}
}

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    BridgeReceiver receiver;

    // H.264 SPS-like packet selects H.264 and is accepted without a crash.
    receiver.consumeRtp(rtp(QByteArray::fromHex("6742c01eda0280"), 10, true));
    assert(receiver.m_codec == BridgeReceiver::Codec::H264);

    // H.264 FU-A start/end packets are reassembled before the marker closes AU.
    receiver.m_codec = BridgeReceiver::Codec::H264;
    receiver.consumeRtp(rtp(QByteArray::fromHex("7c8599"), 11, false));
    receiver.consumeRtp(rtp(QByteArray::fromHex("7c45aabb"), 12, true));
    assert(receiver.m_fragmentedNal.isEmpty());

    // A H.265 VPS-like packet selects the HEVC path.
    receiver.m_haveSequence = false;
    receiver.m_codec = BridgeReceiver::Codec::Unknown;
    receiver.consumeRtp(rtp(QByteArray::fromHex("40010c01"), 20, true));
    assert(receiver.m_codec == BridgeReceiver::Codec::H265);

    // PixelPilot uses RTP payload type 97 for H.265. It must not be discarded
    // by the receiver's H.264-only payload filter.
    receiver.m_haveSequence = false;
    receiver.m_codec = BridgeReceiver::Codec::Unknown;
    const auto packetsBeforeH265 = receiver.m_packets;
    receiver.consumeRtp(rtp(QByteArray::fromHex("40010c01"), 30, true, 97));
    assert(receiver.m_packets == packetsBeforeH265 + 1);
    assert(receiver.m_codec == BridgeReceiver::Codec::H265);

    // PixelPilot's live HEVC stream starts with FU-A type 49 (0x62), not
    // necessarily with a VPS/SPS/PPS packet. RTP type 97 must select H.265.
    receiver.m_haveSequence = false;
    receiver.m_codec = BridgeReceiver::Codec::Unknown;
    receiver.consumeRtp(rtp(QByteArray::fromHex("62018199"), 31, false, 97));
    assert(receiver.m_codec == BridgeReceiver::Codec::H265);

    // H.265 FU packets use the two-byte reconstructed NAL header.
    receiver.m_codec = BridgeReceiver::Codec::H265;
    receiver.consumeRtp(rtp(QByteArray::fromHex("62018999"), 21, false));
    receiver.consumeRtp(rtp(QByteArray::fromHex("62014955"), 22, true));
    assert(receiver.m_fragmentedNal.isEmpty());

    // A sequence gap is observable and clears the in-flight assembly.
    receiver.m_codec = BridgeReceiver::Codec::H264;
    receiver.consumeRtp(rtp(QByteArray::fromHex("6501"), 40, false));
    const auto droppedBefore = receiver.m_droppedPackets;
    receiver.consumeRtp(rtp(QByteArray::fromHex("6502"), 42, true));
    assert(receiver.m_droppedPackets == droppedBefore + 1);
    assert(receiver.m_fragmentedNal.isEmpty());

    // A missing marker must not permanently stall decoding. The next RTP
    // timestamp closes the previous access unit and starts a new one.
    receiver.m_haveSequence = false;
    receiver.m_codec = BridgeReceiver::Codec::H264;
    receiver.resetAssembly();
    receiver.consumeRtp(rtp(QByteArray::fromHex("6501"), 50, false, 96, 1000));
    receiver.consumeRtp(rtp(QByteArray::fromHex("6502"), 51, false, 96, 1000));
    assert(receiver.m_haveAccessUnitTimestamp);
    receiver.consumeRtp(rtp(QByteArray::fromHex("6503"), 52, false, 96, 2000));
    assert(receiver.m_accessUnitTimestamp == 2000);
    assert(receiver.m_haveAccessUnitTimestamp);

    // A complete NAL is flushed even without an RTP marker. This matches the
    // PixelPilot parser, which forwards finished NAL units independently.
    receiver.m_haveSequence = false;
    receiver.m_codec = BridgeReceiver::Codec::H264;
    receiver.resetAssembly();
    receiver.consumeRtp(rtp(QByteArray::fromHex("6504"), 60, false, 96, 3000));
    assert(receiver.m_accessUnit.isEmpty());

    return 0;
}
