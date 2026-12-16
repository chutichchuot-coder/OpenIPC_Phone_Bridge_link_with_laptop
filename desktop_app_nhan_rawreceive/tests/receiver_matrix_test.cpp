#include "BridgeReceiver.hpp"

#include <QCoreApplication>
#include <QDataStream>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QJsonDocument>
#include <QJsonObject>
#include <QEventLoop>
#include <QProcess>
#include <QThread>
#include <QUdpSocket>

#include <functional>

namespace {
constexpr int kCaseCount = 501;
constexpr int kPayloadType = 96;

void put16(QByteArray& data, quint16 value) {
    data.append(static_cast<char>(value >> 8));
    data.append(static_cast<char>(value & 0xff));
}

void put32(QByteArray& data, quint32 value) {
    data.append(static_cast<char>((value >> 24) & 0xff));
    data.append(static_cast<char>((value >> 16) & 0xff));
    data.append(static_cast<char>((value >> 8) & 0xff));
    data.append(static_cast<char>(value & 0xff));
}

quint32 read32(const QByteArray& data, int offset) {
    return (static_cast<quint32>(static_cast<unsigned char>(data[offset])) << 24) |
           (static_cast<quint32>(static_cast<unsigned char>(data[offset + 1])) << 16) |
           (static_cast<quint32>(static_cast<unsigned char>(data[offset + 2])) << 8) |
           static_cast<quint32>(static_cast<unsigned char>(data[offset + 3]));
}

QByteArray makeRtp(const QByteArray& payload, quint16 sequence, quint32 timestamp,
                   bool marker, int csrcCount, bool extension) {
    const int extensionWords = extension ? 1 : 0;
    QByteArray packet;
    packet.reserve(12 + csrcCount * 4 + (extension ? 8 : 0) + payload.size());
    packet.append(static_cast<char>(0x80 | (extension ? 0x10 : 0) | (csrcCount & 0x0f)));
    packet.append(static_cast<char>(kPayloadType | (marker ? 0x80 : 0)));
    put16(packet, sequence);
    put32(packet, timestamp);
    put32(packet, 0x0f000000u + timestamp);
    for (int i = 0; i < csrcCount; ++i) put32(packet, 0x01020300u + static_cast<quint32>(i));
    if (extension) {
        put16(packet, 0xbede);
        put16(packet, static_cast<quint16>(extensionWords));
        put32(packet, timestamp ^ 0x55aa55aaU);
    }
    packet.append(payload);
    return packet;
}

QVector<QByteArray> splitAnnexB(const QByteArray& stream) {
    QVector<QByteArray> nals;
    QVector<int> starts;
    for (int i = 0; i + 3 < stream.size(); ++i) {
        if (stream[i] == '\0' && stream[i + 1] == '\0' && stream[i + 2] == '\1') {
            starts.append(i);
            i += 2;
        } else if (i + 4 < stream.size() && stream[i] == '\0' && stream[i + 1] == '\0' &&
                   stream[i + 2] == '\0' && stream[i + 3] == '\1') {
            starts.append(i);
            i += 3;
        }
    }
    for (int i = 0; i < starts.size(); ++i) {
        const QByteArray fourByteCode("\0\0\0\1", 4);
        const int codeSize = stream.mid(starts[i], 4).startsWith(fourByteCode) ? 4 : 3;
        const int begin = starts[i] + codeSize;
        const int end = i + 1 < starts.size() ? starts[i + 1] : stream.size();
        if (end > begin) nals.append(stream.mid(begin, end - begin));
    }
    return nals;
}

bool spinUntil(QCoreApplication& app, const std::function<bool()>& predicate, int timeoutMs) {
    QElapsedTimer timer;
    timer.start();
    while (!predicate() && timer.elapsed() < timeoutMs) {
        app.processEvents(QEventLoop::AllEvents, 10);
        QThread::msleep(1);
    }
    return predicate();
}

void sendPacket(QUdpSocket& sender, quint16 port, const QByteArray& payload,
                quint16 sequence, quint32 timestamp, bool marker, int csrcCount = 0,
                bool extension = false) {
    sender.writeDatagram(makeRtp(payload, sequence, timestamp, marker, csrcCount, extension),
                         QHostAddress::LocalHost, port);
}

void sendNal(QUdpSocket& sender, quint16 port, const QByteArray& nal, quint16& sequence,
             quint32 timestamp, bool marker, int mtu, int csrcCount, bool extension) {
    if (nal.size() + 1 <= mtu) {
        sendPacket(sender, port, nal, sequence++, timestamp, marker, csrcCount, extension);
        return;
    }
    const int chunkSize = qMax(1, mtu - 2);
    const quint8 header = static_cast<quint8>(nal[0]);
    const quint8 indicator = static_cast<quint8>((header & 0xe0) | 28);
    int offset = 1;
    bool first = true;
    while (offset < nal.size()) {
        const int chunk = qMin(chunkSize, nal.size() - offset);
        QByteArray fu;
        fu.append(static_cast<char>(indicator));
        quint8 fuHeader = static_cast<quint8>(header & 0x1f);
        if (first) fuHeader |= 0x80;
        if (offset + chunk == nal.size()) fuHeader |= 0x40;
        fu.append(static_cast<char>(fuHeader));
        fu.append(nal.constData() + offset, chunk);
        const bool last = offset + chunk == nal.size();
        sendPacket(sender, port, fu, sequence++, timestamp, marker && last, csrcCount, extension);
        offset += chunk;
        first = false;
    }
}

bool sendValidAccessUnit(QUdpSocket& sender, quint16 port, const QVector<QByteArray>& nals,
                         int caseId, int mtu, bool useStap, int csrcCount, bool extension) {
    if (nals.size() < 3) return false;
    quint16 sequence = static_cast<quint16>(1000 + caseId * 17);
    const quint32 timestamp = 90000u + static_cast<quint32>(caseId) * 3000u;
    int lastNal = 0;
    if (useStap) {
        QByteArray stap;
        stap.append(static_cast<char>(24));
        put16(stap, static_cast<quint16>(nals[0].size()));
        stap.append(nals[0]);
        put16(stap, static_cast<quint16>(nals[1].size()));
        stap.append(nals[1]);
        sendPacket(sender, port, stap, sequence++, timestamp, false, csrcCount, extension);
        lastNal = 2;
    }
    for (int i = lastNal; i < nals.size(); ++i) {
        const bool last = i == nals.size() - 1;
        sendNal(sender, port, nals[i], sequence, timestamp, last, mtu, csrcCount, extension);
    }
    return true;
}

QByteArray malformedPayload(int caseId) {
    switch (caseId % 6) {
    case 0: return QByteArray(1, static_cast<char>(0x18));
    case 1: return QByteArray::fromHex("1c80");
    case 2: return QByteArray::fromHex("180001");
    case 3: return QByteArray::fromHex("000000");
    case 4: return QByteArray::fromHex("ffff");
    default: return QByteArray(1300, static_cast<char>(0x05));
    }
}

bool generateFixture(QString& path, QString& error) {
    const QString ffmpeg = qEnvironmentVariable("FFMPEG_BIN", "ffmpeg");
    path = QDir(QDir::tempPath()).filePath(QString("openipc-bridge-%1.h264").arg(QCoreApplication::applicationPid()));
    QFile::remove(path);
    const QStringList args = {
        "-hide_banner", "-loglevel", "error", "-f", "lavfi", "-i",
        "color=c=blue:s=64x64:r=1", "-frames:v", "1", "-pix_fmt", "yuv420p",
        "-c:v", "libx264", "-preset", "ultrafast", "-tune", "zerolatency",
        "-f", "h264", path
    };
    QProcess process;
    process.start(ffmpeg, args);
    if (!process.waitForFinished(15000) || process.exitCode() != 0) {
        error = QString("ffmpeg fixture failed: %1").arg(QString::fromLocal8Bit(process.readAllStandardError()));
        return false;
    }
    QFile fixture(path);
    if (!fixture.open(QIODevice::ReadOnly)) {
        error = "fixture could not be opened";
        return false;
    }
    return true;
}

void writeEvidence(QFile& evidence, const QString& id, const QString& family,
                   const QString& oracle, bool passed, qint64 durationMs,
                   const QString& detail = {}) {
    QJsonObject object{
        {"id", id}, {"family", family}, {"oracle", oracle},
        {"result", passed ? "passed" : "failed"}, {"duration_ms", durationMs},
        {"detail", detail}
    };
    evidence.write(QJsonDocument(object).toJson(QJsonDocument::Compact));
    evidence.write("\n");
}
}

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    QString fixturePath;
    QString error;
    if (!generateFixture(fixturePath, error)) {
        qCritical().noquote() << error;
        return 2;
    }
    QFile fixture(fixturePath);
    if (!fixture.open(QIODevice::ReadOnly)) return 2;
    const QVector<QByteArray> nals = splitAnnexB(fixture.readAll());
    QFile::remove(fixturePath);
    if (nals.size() < 3) {
        qCritical() << "fixture did not contain SPS, PPS and frame NALs";
        return 2;
    }

    QString evidencePath = qEnvironmentVariable("AUDIT_EVIDENCE");
    if (evidencePath.isEmpty()) evidencePath = QDir::current().filePath("audit/receiver-matrix.jsonl");
    QDir().mkpath(QFileInfo(evidencePath).absolutePath());
    QFile evidence(evidencePath);
    if (!evidence.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        qCritical().noquote() << "could not open evidence file" << evidencePath;
        return 2;
    }

    QUdpSocket probe;
    if (!probe.bind(QHostAddress::LocalHost, 0)) return 2;
    const quint16 port = probe.localPort();
    probe.close();

    BridgeReceiver receiver;
    if (!receiver.start(port)) {
        qCritical().noquote() << receiver.status();
        return 2;
    }
    QUdpSocket sender;
    int frames = 0;
    QObject::connect(&receiver, &BridgeReceiver::frameReady, &app,
                     [&frames](const QImage&) { ++frames; });

    int passed = 0;
    int failed = 0;
    for (int caseId = 1; caseId <= kCaseCount; ++caseId) {
        QElapsedTimer timer;
        timer.start();
        const int before = frames;
        bool expectedFrame = false;
        QString family;
        QString oracle;
        QString detail;

        if (caseId <= 160) {
            family = "valid-fu-boundaries";
            oracle = "one decoded frame";
            expectedFrame = sendValidAccessUnit(sender, port, nals, caseId,
                                                180 + (caseId % 1000), false,
                                                caseId % 4, caseId % 5 == 0);
        } else if (caseId <= 240) {
            family = "valid-stap-and-fu";
            oracle = "one decoded frame";
            expectedFrame = sendValidAccessUnit(sender, port, nals, caseId,
                                                220 + (caseId % 700), true,
                                                caseId % 4, caseId % 3 == 0);
        } else if (caseId <= 330) {
            family = "valid-rtp-header-variants";
            oracle = "one decoded frame";
            expectedFrame = sendValidAccessUnit(sender, port, nals, caseId,
                                                260 + (caseId % 800), false,
                                                caseId % 16, caseId % 2 == 0);
        } else if (caseId <= 380) {
            family = "invalid-rtp-header-or-payload";
            oracle = "no decoded frame and receiver remains alive";
            QByteArray packet = malformedPayload(caseId);
            if (caseId % 3 == 0) packet.prepend(QByteArray(12, '\0'));
            if (caseId % 4 == 0 && packet.size() >= 2) packet[0] = static_cast<char>(0x40);
            sendPacket(sender, port, packet, static_cast<quint16>(50000 + caseId),
                       static_cast<quint32>(caseId), false, caseId % 3, caseId % 2 == 0);
        } else if (caseId <= 430) {
            family = "sequence-gap-recovery";
            oracle = "corrupt access unit is discarded and next valid frame decodes";
            const quint16 gapBase = static_cast<quint16>(20000 + caseId * 3);
            sendPacket(sender, port, nals[0], gapBase, static_cast<quint32>(caseId), false);
            expectedFrame = sendValidAccessUnit(sender, port, nals, caseId,
                                                300 + (caseId % 500), false, 0, false);
        } else if (caseId <= 480) {
            family = "truncated-fu-recovery";
            oracle = "incomplete FU-A does not decode a frame";
            const QByteArray nal = nals.last();
            QByteArray fu;
            fu.append(static_cast<char>((static_cast<quint8>(nal[0]) & 0xe0) | 28));
            fu.append(static_cast<char>((static_cast<quint8>(nal[0]) & 0x1f) | 0x80));
            fu.append(nal.constData() + 1, qMin(20, nal.size() - 1));
            sendPacket(sender, port, fu, static_cast<quint16>(30000 + caseId),
                       static_cast<quint32>(caseId), true, 0, false);
        } else {
            family = "boundary-empty-and-unknown";
            oracle = "boundary packet is ignored without a crash or frame";
            const QByteArray packet = (caseId % 2 == 0) ? QByteArray() : malformedPayload(caseId);
            sendPacket(sender, port, packet, static_cast<quint16>(40000 + caseId),
                       static_cast<quint32>(caseId), true);
        }

        if (expectedFrame) {
            if (!spinUntil(app, [&frames, before] { return frames > before; }, 1500)) {
                detail = "frame signal not observed";
            }
        } else {
            spinUntil(app, [&app] {
                app.processEvents(QEventLoop::AllEvents, 10);
                return false;
            }, 15);
        }
        const bool passedCase = expectedFrame ? frames > before : frames == before;
        if (passedCase) ++passed;
        else ++failed;
        writeEvidence(evidence, QString("receiver/%1/%2").arg(family).arg(caseId, 3, 10, QLatin1Char('0')),
                      family, oracle, passedCase, timer.elapsed(), detail);
    }

    receiver.stop();
    evidence.close();
    qInfo().noquote() << QString("receiver_matrix executed=%1 passed=%2 failed=%3 evidence=%4")
                             .arg(kCaseCount).arg(passed).arg(failed).arg(evidencePath);
    return failed == 0 ? 0 : 1;
}
