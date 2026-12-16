#pragma once

#include <QByteArray>
#include <QImage>
#include <QObject>
#include <QStringList>
#include <QTimer>
#include <QUdpSocket>

struct AVCodecContext;
struct AVFrame;
struct SwsContext;

class BridgeReceiver final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    Q_PROPERTY(QString stats READ stats NOTIFY statsChanged)
    Q_PROPERTY(bool running READ running NOTIFY runningChanged)
    Q_PROPERTY(quint64 frameRevision READ frameRevision NOTIFY frameRevisionChanged)

public:
    explicit BridgeReceiver(QObject* parent = nullptr);
    ~BridgeReceiver() override;

    QString status() const { return m_status; }
    QString stats() const { return m_stats; }
    bool running() const { return m_running; }
    quint64 frameRevision() const { return m_frames; }

    Q_INVOKABLE QStringList localAddresses() const;
    Q_INVOKABLE bool start(int port);
    Q_INVOKABLE void stop();

signals:
    void frameReady(const QImage& frame);
    void statusChanged();
    void statsChanged();
    void runningChanged();
    void frameRevisionChanged();

private slots:
    void readDatagrams();
    void refreshStats();

private:
    enum class Codec { Unknown, H264, H265 };

    void setStatus(const QString& value);
    void consumeRtp(const QByteArray& packet);
    void consumeVideoPayload(const QByteArray& payload, bool marker, quint32 timestamp, int payloadType);
    void consumeH264Payload(const QByteArray& payload, bool marker, quint32 timestamp);
    void consumeH265Payload(const QByteArray& payload, bool marker, quint32 timestamp);
    void detectCodec(const QByteArray& payload);
    void appendNal(const char* data, int size);
    void finishAccessUnit(quint32 timestamp);
    bool ensureDecoder(int codecId);
    void decodeAccessUnit(const QByteArray& accessUnit);
    void releaseDecoder();
    void resetAssembly();

    QUdpSocket m_socket;
    QTimer* m_statsTimer = nullptr;
    QString m_status = QStringLiteral("Chưa khởi động");
    QString m_stats = QStringLiteral("Chưa có dữ liệu");
    bool m_running = false;
    bool m_haveSequence = false;
    quint16 m_expectedSequence = 0;
    quint64 m_packets = 0;
    quint64 m_droppedPackets = 0;
    quint64 m_frames = 0;
    quint64 m_bytes = 0;
    QByteArray m_accessUnit;
    QByteArray m_fragmentedNal;
    bool m_haveAccessUnitTimestamp = false;
    quint32 m_accessUnitTimestamp = 0;
    Codec m_codec = Codec::Unknown;
    int m_codecId = 0;
    AVCodecContext* m_codecContext = nullptr;
    AVFrame* m_frame = nullptr;
    SwsContext* m_scaler = nullptr;
    int m_scaledWidth = 0;
    int m_scaledHeight = 0;
};
