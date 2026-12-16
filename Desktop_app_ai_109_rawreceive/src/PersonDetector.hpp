#pragma once

#include <QImage>
#include <QObject>
#include <QMutex>
#include <QThread>
#include <QWaitCondition>

#include <opencv2/core/mat.hpp>

#include "HardwareInfo.hpp"

#include <atomic>
#include <QString>
#include <vector>

struct PersonDetection {
    cv::Rect box;
    float confidence = 0.0F;
    int classId = -1;
};

class PersonDetector final : public QObject {
    Q_OBJECT

public:
    explicit PersonDetector(QString modelPath, QObject* parent = nullptr);
    PersonDetector(QString modelPath, InferenceConfiguration configuration,
                   QObject* parent = nullptr);
    ~PersonDetector() override;

    Q_PROPERTY(double sensitivity READ sensitivity WRITE setSensitivity NOTIFY sensitivityChanged)
    Q_PROPERTY(bool legacySensitivity READ legacySensitivity WRITE setLegacySensitivity NOTIFY legacySensitivityChanged)

    double sensitivity() const noexcept { return static_cast<double>(m_sensitivity.load()); }
    bool legacySensitivity() const noexcept { return m_legacySensitivity.load(); }
    Q_INVOKABLE void setSensitivity(double value);
    Q_INVOKABLE void setLegacySensitivity(bool enabled);

    void submit(const QImage& frame);
    void stop();

    static std::vector<PersonDetection> decodeDetections(
        const std::vector<cv::Mat>& outputs,
        const cv::Size& frameSize,
        float confidenceThreshold,
        float scale = 1.0F,
        cv::Point padding = {});

    static QImage drawDetections(const QImage& frame,
                                 const std::vector<PersonDetection>& detections);

signals:
    void frameReady(const QImage& frame, int personCount);
    void error(const QString& message);
    void sensitivityChanged();
    void legacySensitivityChanged();

private:
    void processLoop();

    QString m_modelPath;
    InferenceConfiguration m_configuration;
    QThread m_thread;
    QMutex m_mutex;
    QWaitCondition m_wake;
    QImage m_pendingFrame;
    bool m_hasPendingFrame = false;
    std::atomic_bool m_stopping = false;
    std::atomic<float> m_sensitivity = 0.95F;
    std::atomic_bool m_legacySensitivity = false;
};
