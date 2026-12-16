#include "BridgeReceiver.hpp"

#include <QHostAddress>
#include <QNetworkInterface>
#include <QTimer>

#include <algorithm>
#include <cstring>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/imgutils.h>
#include <libavutil/pixfmt.h>
#include <libswscale/swscale.h>
}

namespace {
QByteArray startCode() {
    return QByteArray("\0\0\0\1", 4);
}

constexpr int kRtpPayloadTypeH264 = 96;
constexpr int kRtpPayloadTypeH265 = 97;
}

BridgeReceiver::BridgeReceiver(QObject* parent) : QObject(parent) {
    connect(&m_socket, &QUdpSocket::readyRead, this, &BridgeReceiver::readDatagrams);
    m_statsTimer = new QTimer(this);
    m_statsTimer->setInterval(1000);
    connect(m_statsTimer, &QTimer::timeout, this, &BridgeReceiver::refreshStats);
}

BridgeReceiver::~BridgeReceiver() {
    stop();
    releaseDecoder();
}

QStringList BridgeReceiver::localAddresses() const {
    QStringList result;
    for (const auto& interface : QNetworkInterface::allInterfaces()) {
        if (!(interface.flags() & QNetworkInterface::IsUp) ||
            !(interface.flags() & QNetworkInterface::IsRunning)) continue;
        for (const auto& entry : interface.addressEntries()) {
            const auto address = entry.ip();
            if (address.protocol() == QAbstractSocket::IPv4Protocol && !address.isLoopback()) {
                result << address.toString();
            }
        }
    }
    return result;
}

bool BridgeReceiver::start(int port) {
    stop();
    if (port < 1 || port > 65535) {
        setStatus(QStringLiteral("Port không hợp lệ"));
        return false;
    }
    if (!m_socket.bind(QHostAddress::AnyIPv4, static_cast<quint16>(port),
                       QUdpSocket::ShareAddress | QUdpSocket::ReuseAddressHint)) {
        setStatus(QStringLiteral("Không bind được UDP %1: %2").arg(port).arg(m_socket.errorString()));
        return false;
    }
    m_packets = m_droppedPackets = m_frames = m_bytes = 0;
    m_haveSequence = false;
    m_expectedSequence = 0;
    m_codec = Codec::Unknown;
    m_codecId = AV_CODEC_ID_NONE;
    resetAssembly();
    releaseDecoder();
    m_running = true;
    emit runningChanged();
    setStatus(QStringLiteral("Đang nghe raw RTP UDP %1").arg(port));
    m_statsTimer->start();
    return true;
}

void BridgeReceiver::stop() {
    if (!m_running && !m_socket.isOpen()) return;
    m_socket.close();
    m_statsTimer->stop();
    m_running = false;
    resetAssembly();
    emit runningChanged();
    setStatus(QStringLiteral("Đã dừng"));
}

void BridgeReceiver::readDatagrams() {
    while (m_socket.hasPendingDatagrams()) {
        QByteArray packet;
        packet.resize(static_cast<int>(m_socket.pendingDatagramSize()));
        QHostAddress sender;
        quint16 senderPort = 0;
        m_socket.readDatagram(packet.data(), packet.size(), &sender, &senderPort);
        Q_UNUSED(sender)
        Q_UNUSED(senderPort)
        m_bytes += static_cast<quint64>(packet.size());
        consumeRtp(packet);
    }
}

void BridgeReceiver::consumeRtp(const QByteArray& packet) {
    if (packet.size() < 12) return;
    const auto* data = reinterpret_cast<const uint8_t*>(packet.constData());
    const int payloadType = data[1] & 0x7f;
    if ((data[0] >> 6) != 2 ||
        (payloadType != kRtpPayloadTypeH264 && payloadType != kRtpPayloadTypeH265)) return;

    const bool marker = (data[1] & 0x80) != 0;
    const quint16 sequence = static_cast<quint16>((data[2] << 8) | data[3]);
    const quint32 timestamp = (static_cast<quint32>(data[4]) << 24) |
                              (static_cast<quint32>(data[5]) << 16) |
                              (static_cast<quint32>(data[6]) << 8) |
                              static_cast<quint32>(data[7]);
    int headerSize = 12 + ((data[0] & 0x0f) * 4);
    if (packet.size() < headerSize) return;
    if ((data[0] & 0x10) != 0) {
        if (packet.size() < headerSize + 4) return;
        const int extensionWords = (data[headerSize + 2] << 8) | data[headerSize + 3];
        headerSize += 4 + extensionWords * 4;
    }
    if (headerSize >= packet.size()) return;

    if (m_haveSequence && sequence != m_expectedSequence) {
        ++m_droppedPackets;
        resetAssembly();
    }
    m_haveSequence = true;
    m_expectedSequence = static_cast<quint16>(sequence + 1);
    ++m_packets;

    // Some senders do not set the RTP marker bit reliably. RTP timestamps
    // still delimit video frames, so flush the previous access unit when the
    // timestamp changes instead of waiting forever for a marker.
    if (m_haveAccessUnitTimestamp && timestamp != m_accessUnitTimestamp &&
        (!m_accessUnit.isEmpty() || !m_fragmentedNal.isEmpty())) {
        finishAccessUnit(m_accessUnitTimestamp);
    }
    m_accessUnitTimestamp = timestamp;
    m_haveAccessUnitTimestamp = true;
    consumeVideoPayload(packet.mid(headerSize), marker, timestamp, payloadType);
}

void BridgeReceiver::detectCodec(const QByteArray& payload) {
    if (m_codec != Codec::Unknown || payload.isEmpty()) return;
    const auto* data = reinterpret_cast<const uint8_t*>(payload.constData());
    const int h264Type = data[0] & 0x1f;
    const int h265Type = (payload.size() >= 2) ? ((data[0] >> 1) & 0x3f) : -1;
    if (h264Type == 5 || h264Type == 7 || h264Type == 8) {
        m_codec = Codec::H264;
    } else if (h265Type == 32 || h265Type == 33 || h265Type == 34) {
        m_codec = Codec::H265;
    } else {
        // H.264 is the compatibility default for a stream that begins in the
        // middle of a GOP without SPS/PPS.
        m_codec = Codec::H264;
    }
    setStatus(m_codec == Codec::H265 ? QStringLiteral("Raw RTP H.265")
                                     : QStringLiteral("Raw RTP H.264"));
}

void BridgeReceiver::consumeVideoPayload(const QByteArray& payload, bool marker, quint32 timestamp,
                                         int payloadType) {
    if (payload.isEmpty()) return;
    // PixelPilot assigns RTP payload type 96 to H.264 and 97 to H.265. FU-A
    // H.265 packets have NAL type 49, so content-only detection incorrectly
    // classified a live HEVC stream as H.264. The RTP payload type is the
    // authoritative codec signal; inspect NAL content only as a fallback.
    if (payloadType == kRtpPayloadTypeH265) {
        if (m_codec != Codec::H265) {
            m_codec = Codec::H265;
            setStatus(QStringLiteral("Raw RTP H.265"));
        }
    } else if (payloadType == kRtpPayloadTypeH264) {
        if (m_codec != Codec::H264) {
            m_codec = Codec::H264;
            setStatus(QStringLiteral("Raw RTP H.264"));
        }
    } else {
        detectCodec(payload);
    }
    if (m_codec == Codec::H265) {
        consumeH265Payload(payload, marker, timestamp);
    } else {
        consumeH264Payload(payload, marker, timestamp);
    }
}

void BridgeReceiver::consumeH264Payload(const QByteArray& payload, bool marker, quint32 timestamp) {
    const auto* data = reinterpret_cast<const uint8_t*>(payload.constData());
    const int type = data[0] & 0x1f;
    bool nalCompleted = false;
    if (type >= 1 && type <= 23) {
        appendNal(payload.constData(), payload.size());
        nalCompleted = true;
    } else if (type == 24) {
        int offset = 1;
        while (offset + 2 <= payload.size()) {
            const int size = (data[offset] << 8) | data[offset + 1];
            offset += 2;
            if (size <= 0 || offset + size > payload.size()) break;
            appendNal(payload.constData() + offset, size);
            nalCompleted = true;
            offset += size;
        }
    } else if (type == 28 && payload.size() >= 2) {
        const uint8_t fuHeader = data[1];
        const bool start = (fuHeader & 0x80) != 0;
        const bool end = (fuHeader & 0x40) != 0;
        const uint8_t nalHeader = static_cast<uint8_t>((data[0] & 0xe0) | (fuHeader & 0x1f));
        if (start) {
            m_fragmentedNal = startCode();
            m_fragmentedNal.append(static_cast<char>(nalHeader));
            m_fragmentedNal.append(payload.constData() + 2, payload.size() - 2);
        } else if (!m_fragmentedNal.isEmpty()) {
            m_fragmentedNal.append(payload.constData() + 2, payload.size() - 2);
        }
        if (end && !m_fragmentedNal.isEmpty()) {
            m_accessUnit.append(m_fragmentedNal);
            m_fragmentedNal.clear();
            nalCompleted = true;
        }
    }
    // PixelPilot's parser emits completed NAL units without relying on the
    // RTP marker bit. Decode a complete NAL immediately when marker is absent;
    // marker remains supported for senders that mark full access units.
    if (marker || (!marker && nalCompleted)) finishAccessUnit(timestamp);
}

void BridgeReceiver::consumeH265Payload(const QByteArray& payload, bool marker, quint32 timestamp) {
    if (payload.size() < 2) return;
    const auto* data = reinterpret_cast<const uint8_t*>(payload.constData());
    const int type = (data[0] >> 1) & 0x3f;
    bool nalCompleted = false;
    if (type == 48) {
        int offset = 2;
        while (offset + 2 <= payload.size()) {
            const int size = (data[offset] << 8) | data[offset + 1];
            offset += 2;
            if (size <= 0 || offset + size > payload.size()) break;
            appendNal(payload.constData() + offset, size);
            nalCompleted = true;
            offset += size;
        }
    } else if (type == 49 && payload.size() >= 3) {
        const uint8_t fuHeader = data[2];
        const bool start = (fuHeader & 0x80) != 0;
        const bool end = (fuHeader & 0x40) != 0;
        const uint8_t nalType = fuHeader & 0x3f;
        const uint8_t nalHeader[2] = {
            static_cast<uint8_t>((data[0] & 0x81) | (nalType << 1)), data[1]};
        if (start) {
            m_fragmentedNal = startCode();
            m_fragmentedNal.append(reinterpret_cast<const char*>(nalHeader), 2);
            m_fragmentedNal.append(payload.constData() + 3, payload.size() - 3);
        } else if (!m_fragmentedNal.isEmpty()) {
            m_fragmentedNal.append(payload.constData() + 3, payload.size() - 3);
        }
        if (end && !m_fragmentedNal.isEmpty()) {
            m_accessUnit.append(m_fragmentedNal);
            m_fragmentedNal.clear();
            nalCompleted = true;
        }
    } else {
        appendNal(payload.constData(), payload.size());
        nalCompleted = true;
    }
    if (marker || (!marker && nalCompleted)) finishAccessUnit(timestamp);
}

void BridgeReceiver::appendNal(const char* data, int size) {
    if (size <= 0) return;
    m_accessUnit.append(startCode());
    m_accessUnit.append(data, size);
}

void BridgeReceiver::finishAccessUnit(quint32) {
    if (!m_fragmentedNal.isEmpty()) {
        m_accessUnit.append(m_fragmentedNal);
        m_fragmentedNal.clear();
    }
    if (m_accessUnit.isEmpty()) return;
    decodeAccessUnit(m_accessUnit);
    m_accessUnit.clear();
    m_haveAccessUnitTimestamp = false;
}

bool BridgeReceiver::ensureDecoder(int codecId) {
    if (m_codecContext && m_codecId == codecId) return true;
    releaseDecoder();
    const AVCodec* decoder = avcodec_find_decoder(static_cast<AVCodecID>(codecId));
    if (!decoder) return false;
    m_codecContext = avcodec_alloc_context3(decoder);
    if (!m_codecContext) return false;
    m_codecContext->thread_count = 1;
    m_codecContext->flags2 |= AV_CODEC_FLAG2_FAST;
    if (avcodec_open2(m_codecContext, decoder, nullptr) < 0) {
        releaseDecoder();
        return false;
    }
    m_frame = av_frame_alloc();
    if (!m_frame) {
        releaseDecoder();
        return false;
    }
    m_codecId = codecId;
    return true;
}

void BridgeReceiver::decodeAccessUnit(const QByteArray& accessUnit) {
    const int codecId = m_codec == Codec::H265 ? AV_CODEC_ID_HEVC : AV_CODEC_ID_H264;
    if (!ensureDecoder(codecId)) {
        setStatus(QStringLiteral("Không mở được decoder raw %1")
                      .arg(m_codec == Codec::H265 ? QStringLiteral("H.265") : QStringLiteral("H.264")));
        return;
    }
    AVPacket* packet = av_packet_alloc();
    if (!packet) return;
    if (av_new_packet(packet, accessUnit.size()) < 0) {
        av_packet_free(&packet);
        return;
    }
    std::memcpy(packet->data, accessUnit.constData(), static_cast<size_t>(accessUnit.size()));
    if (avcodec_send_packet(m_codecContext, packet) >= 0) {
        while (avcodec_receive_frame(m_codecContext, m_frame) == 0) {
            if (!m_scaler || m_scaledWidth != m_frame->width || m_scaledHeight != m_frame->height) {
                if (m_scaler) sws_freeContext(m_scaler);
                m_scaler = sws_getContext(m_frame->width, m_frame->height,
                                          static_cast<AVPixelFormat>(m_frame->format),
                                          m_frame->width, m_frame->height, AV_PIX_FMT_RGBA,
                                          SWS_FAST_BILINEAR, nullptr, nullptr, nullptr);
                m_scaledWidth = m_frame->width;
                m_scaledHeight = m_frame->height;
            }
            if (!m_scaler) continue;
            QImage image(m_frame->width, m_frame->height, QImage::Format_RGBA8888);
            uint8_t* destination[] = {image.bits(), nullptr, nullptr, nullptr};
            int lines[] = {static_cast<int>(image.bytesPerLine()), 0, 0, 0};
            sws_scale(m_scaler, m_frame->data, m_frame->linesize, 0, m_frame->height, destination, lines);
            ++m_frames;
            emit frameReady(image);
            emit frameRevisionChanged();
        }
    }
    av_packet_free(&packet);
}

void BridgeReceiver::releaseDecoder() {
    if (m_scaler) sws_freeContext(m_scaler);
    m_scaler = nullptr;
    if (m_frame) av_frame_free(&m_frame);
    if (m_codecContext) avcodec_free_context(&m_codecContext);
    m_codecId = AV_CODEC_ID_NONE;
    m_scaledWidth = m_scaledHeight = 0;
}

void BridgeReceiver::resetAssembly() {
    m_accessUnit.clear();
    m_fragmentedNal.clear();
    m_haveAccessUnitTimestamp = false;
    m_accessUnitTimestamp = 0;
}

void BridgeReceiver::refreshStats() {
    const QString codec = m_codec == Codec::H265 ? QStringLiteral("H265")
                         : m_codec == Codec::H264 ? QStringLiteral("H264")
                                                  : QStringLiteral("raw");
    m_stats = QStringLiteral("%1  ·  Packets %2  ·  Dropped %3  ·  Frames %4  ·  Data %5 KB")
                  .arg(codec).arg(m_packets).arg(m_droppedPackets).arg(m_frames).arg(m_bytes / 1024);
    emit statsChanged();
}

void BridgeReceiver::setStatus(const QString& value) {
    if (m_status == value) return;
    m_status = value;
    emit statusChanged();
}
