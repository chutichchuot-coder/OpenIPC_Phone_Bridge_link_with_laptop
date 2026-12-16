#include "HardwareInfo.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>
#include <iostream>

namespace {
constexpr int kCaseCount = 501;

void writeCase(QFile& evidence, int caseId, const QString& family,
               const QString& detail, bool passed, qint64 durationMs) {
    QJsonObject object;
    object["id"] = QString("hardware/%1").arg(caseId, 3, 10, QLatin1Char('0'));
    object["family"] = family;
    object["detail"] = detail;
    object["oracle"] = "backend selection is deterministic, prioritized and bounded";
    object["result"] = passed ? "passed" : "failed";
    object["duration_ms"] = durationMs;
    evidence.write(QJsonDocument(object).toJson(QJsonDocument::Compact));
    evidence.write("\n");
}

bool expectedCuda(const HardwareCapabilities& capabilities) {
    return capabilities.cudaDriver && capabilities.openCvCuda;
}

bool expectedOpenCl(const HardwareCapabilities& capabilities) {
    return !expectedCuda(capabilities) && capabilities.openClRuntime &&
           capabilities.openCvOpenCl;
}

int runSelectionMatrix(QFile& evidence) {
    int failures = 0;
    for (int caseId = 1; caseId <= kCaseCount; ++caseId) {
        QElapsedTimer timer;
        timer.start();
        HardwareCapabilities capabilities;
        capabilities.cpuName = caseId % 3 == 0
            ? QStringLiteral("11th Gen Intel(R) Core(TM) i7-1165G7")
            : QStringLiteral("Generic CPU %1").arg(caseId);
        capabilities.gpuName = caseId % 2 == 0
            ? QStringLiteral("Intel(R) Iris(R) Xe Graphics")
            : QStringLiteral("NVIDIA RTX test adapter %1").arg(caseId);
        capabilities.logicalProcessors = 1 + (caseId % 32);
        capabilities.cudaDriver = caseId % 5 == 0;
        capabilities.cudaDevices = capabilities.cudaDriver ? 1 + (caseId % 3) : 0;
        capabilities.openCvCuda = caseId % 7 == 0;
        capabilities.openCvCudaFp16 = capabilities.openCvCuda && caseId % 2 == 0;
        capabilities.openClRuntime = caseId % 3 != 0;
        capabilities.openCvOpenCl = caseId % 4 != 0;
        capabilities.openCvOpenClFp16 = capabilities.openCvOpenCl && caseId % 2 == 1;

        const InferenceConfiguration configuration = HardwareInfo::select(capabilities);
        const bool accelerator = expectedCuda(capabilities) || expectedOpenCl(capabilities);
        bool passed = configuration.cpuThreads ==
                          (accelerator ? 1 : std::clamp(capabilities.logicalProcessors, 1, 8)) &&
                      !configuration.backendName.isEmpty();
        if (expectedCuda(capabilities)) {
            passed = passed && configuration.backend == cv::dnn::DNN_BACKEND_CUDA &&
                     (configuration.target == cv::dnn::DNN_TARGET_CUDA ||
                      configuration.target == cv::dnn::DNN_TARGET_CUDA_FP16) &&
                     configuration.cpuThreads == 1;
        } else if (expectedOpenCl(capabilities)) {
            passed = passed && configuration.backend == cv::dnn::DNN_BACKEND_OPENCV &&
                     (configuration.target == cv::dnn::DNN_TARGET_OPENCL ||
                      configuration.target == cv::dnn::DNN_TARGET_OPENCL_FP16) &&
                     configuration.cpuThreads == 1;
        } else {
            passed = passed && configuration.backend == cv::dnn::DNN_BACKEND_OPENCV &&
                     configuration.target == cv::dnn::DNN_TARGET_CPU;
        }

        if (!passed) ++failures;
        writeCase(evidence, caseId, QStringLiteral("backend-selection-matrix"),
                  QStringLiteral("cpu=%1 cudaDriver=%2 cudaBackend=%3 opencl=%4 openclBackend=%5")
                      .arg(capabilities.cpuName)
                      .arg(capabilities.cudaDriver)
                      .arg(capabilities.openCvCuda)
                      .arg(capabilities.openClRuntime)
                      .arg(capabilities.openCvOpenCl),
                  passed, timer.elapsed());
    }
    return failures;
}

}  // namespace

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    const QString evidencePath = qEnvironmentVariable(
        "AUDIT_EVIDENCE_HARDWARE",
        QDir::current().filePath("audit/hardware-info-ultra.jsonl"));
    QDir().mkpath(QFileInfo(evidencePath).absolutePath());
    QFile evidence(evidencePath);
    if (!evidence.open(QIODevice::WriteOnly | QIODevice::Truncate)) return 2;

    const int failures = runSelectionMatrix(evidence);
    const HardwareInfo actual;
    const bool actualScanPassed = !actual.cpuName().isEmpty() &&
                                  !actual.gpuName().isEmpty() &&
                                  actual.logicalProcessors() > 0 &&
                                  !actual.backendName().isEmpty() &&
                                  !actual.optimizationSummary().isEmpty();
    writeCase(evidence, kCaseCount + 1, QStringLiteral("actual-host-scan"),
              actual.summary() + QStringLiteral(" | ") + actual.optimizationSummary(),
              actualScanPassed, 0);
    evidence.close();

    std::cout << "hardware_selection_cases_executed=" << kCaseCount
              << " hardware_selection_failures=" << failures
              << " actual_host_scan=" << (actualScanPassed ? "passed" : "failed")
              << " cpu=" << actual.cpuName().toStdString()
              << " gpu=" << actual.gpuName().toStdString()
              << " backend=" << actual.backendName().toStdString()
              << " optimization=" << actual.optimizationSummary().toStdString()
              << " evidence=" << evidencePath.toStdString() << '\n';
    return failures == 0 && actualScanPassed ? 0 : 1;
}
