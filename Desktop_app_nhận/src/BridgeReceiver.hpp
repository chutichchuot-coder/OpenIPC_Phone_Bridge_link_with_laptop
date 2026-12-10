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
    void setStatus(const QString& value);
    void consumeRtp(const QByteArray& packet);
    void consumeH264Payload(const QByteArray& payload, bool marker, quint32 timestamp);
    void appendNal(const char* data, int size);
    void finishAccessUnit(quint32 timestamp);
    bool ensureDecoder();
    void decodeAccessUnit(const QByteArray& accessUnit);
    void releaseDecoder();

    QUdpSocket m_socket;
    QTimer* m_statsTimer = nullptr;
    QString m_status = "Chưa khởi động";
    QString m_stats = "Chưa có dữ liệu";
    bool m_running = false;
    bool m_haveSequence = false;
    quint16 m_expectedSequence = 0;
    quint64 m_packets = 0;
    quint64 m_droppedPackets = 0;
    quint64 m_frames = 0;
    quint64 m_bytes = 0;
    QByteArray m_accessUnit;
    QByteArray m_fragmentedNal;
    AVCodecContext* m_codec = nullptr;
    AVFrame* m_frame = nullptr;
    SwsContext* m_scaler = nullptr;
    int m_scaledWidth = 0;
    int m_scaledHeight = 0;
};
