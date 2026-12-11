#pragma once

#include <QObject>
#include <QString>

#include <opencv2/dnn/dnn.hpp>

struct HardwareCapabilities {
    QString cpuName;
    QString gpuName;
    int logicalProcessors = 1;
    bool cudaDriver = false;
    int cudaDevices = 0;
    bool openCvCuda = false;
    bool openCvCudaFp16 = false;
    bool openClRuntime = false;
    bool openCvOpenCl = false;
    bool openCvOpenClFp16 = false;
};

struct InferenceConfiguration {
    cv::dnn::Backend backend = cv::dnn::DNN_BACKEND_OPENCV;
    cv::dnn::Target target = cv::dnn::DNN_TARGET_CPU;
    int cpuThreads = 1;
    QString backendName = QStringLiteral("OpenCV CPU");
    QString detail;
};

class HardwareInfo final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString cpuName READ cpuName CONSTANT)
    Q_PROPERTY(QString gpuName READ gpuName CONSTANT)
    Q_PROPERTY(int logicalProcessors READ logicalProcessors CONSTANT)
    Q_PROPERTY(bool cudaDriver READ cudaDriver CONSTANT)
    Q_PROPERTY(bool openCvCuda READ openCvCuda CONSTANT)
    Q_PROPERTY(QString backendName READ backendName CONSTANT)
    Q_PROPERTY(QString summary READ summary CONSTANT)
    Q_PROPERTY(QString optimizationSummary READ optimizationSummary CONSTANT)

public:
    explicit HardwareInfo(QObject* parent = nullptr);

    static HardwareCapabilities scan();
    static InferenceConfiguration select(const HardwareCapabilities& capabilities);
    static InferenceConfiguration cpuFallback(int logicalProcessors = 1);

    const HardwareCapabilities& capabilities() const noexcept { return m_capabilities; }
    const InferenceConfiguration& configuration() const noexcept { return m_configuration; }

    QString cpuName() const { return m_capabilities.cpuName; }
    QString gpuName() const { return m_capabilities.gpuName; }
    int logicalProcessors() const noexcept { return m_capabilities.logicalProcessors; }
    bool cudaDriver() const noexcept { return m_capabilities.cudaDriver; }
    bool openCvCuda() const noexcept { return m_capabilities.openCvCuda; }
    QString backendName() const { return m_configuration.backendName; }
    QString summary() const;
    QString optimizationSummary() const { return m_optimizationSummary; }

private:
    HardwareCapabilities m_capabilities;
    InferenceConfiguration m_configuration;
    QString m_optimizationSummary;
};
