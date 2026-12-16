#include "HardwareInfo.hpp"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QThread>

#include <opencv2/core/ocl.hpp>

#include <algorithm>
#include <string>
#include <thread>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dxgi.h>
#endif

namespace {

QString detectCpuName() {
#ifdef _WIN32
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE,
                      L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0",
                      0, KEY_READ, &key) != ERROR_SUCCESS) {
        return QStringLiteral("Unknown CPU");
    }

    wchar_t buffer[256]{};
    DWORD size = sizeof(buffer);
    const LONG result = RegQueryValueExW(key, L"ProcessorNameString", nullptr, nullptr,
                                         reinterpret_cast<LPBYTE>(buffer), &size);
    RegCloseKey(key);
    if (result != ERROR_SUCCESS || buffer[0] == L'\0') return QStringLiteral("Unknown CPU");
    return QString::fromWCharArray(buffer).trimmed();
#else
    return QStringLiteral("Unknown CPU");
#endif
}

QString detectGpuName() {
#ifdef _WIN32
    IDXGIFactory1* factory = nullptr;
    if (FAILED(CreateDXGIFactory1(IID_IDXGIFactory1,
                                  reinterpret_cast<void**>(&factory)))) {
        return QStringLiteral("GPU not detected");
    }

    QString result = QStringLiteral("GPU not detected");
    for (UINT index = 0;; ++index) {
        IDXGIAdapter1* adapter = nullptr;
        if (factory->EnumAdapters1(index, &adapter) == DXGI_ERROR_NOT_FOUND) break;
        if (!adapter) continue;
        DXGI_ADAPTER_DESC1 description{};
        if (SUCCEEDED(adapter->GetDesc1(&description)) &&
            !(description.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) {
            result = QString::fromWCharArray(description.Description).trimmed();
            adapter->Release();
            break;
        }
        adapter->Release();
    }
    factory->Release();
    return result;
#else
    return QStringLiteral("GPU not detected");
#endif
}

void detectCudaDriver(HardwareCapabilities* capabilities) {
#ifdef _WIN32
    HMODULE module = LoadLibraryW(L"nvcuda.dll");
    if (!module) return;

    using CuInit = int(WINAPI*)(unsigned int);
    using CuDeviceGetCount = int(WINAPI*)(int*);
    const auto cuInit = reinterpret_cast<CuInit>(GetProcAddress(module, "cuInit"));
    const auto cuDeviceGetCount = reinterpret_cast<CuDeviceGetCount>(
        GetProcAddress(module, "cuDeviceGetCount"));
    int deviceCount = 0;
    if (cuInit && cuDeviceGetCount && cuInit(0) == 0 &&
        cuDeviceGetCount(&deviceCount) == 0 && deviceCount > 0) {
        capabilities->cudaDriver = true;
        capabilities->cudaDevices = deviceCount;
    }
    FreeLibrary(module);
#else
    Q_UNUSED(capabilities)
#endif
}

void detectOpenCvBackends(HardwareCapabilities* capabilities) {
    try {
        for (const auto& available : cv::dnn::getAvailableBackends()) {
            if (available.first == cv::dnn::DNN_BACKEND_CUDA) {
                capabilities->openCvCuda = true;
                capabilities->openCvCudaFp16 =
                    capabilities->openCvCudaFp16 ||
                    available.second == cv::dnn::DNN_TARGET_CUDA_FP16;
            }
            if (available.first == cv::dnn::DNN_BACKEND_OPENCV) {
                capabilities->openCvOpenCl =
                    capabilities->openCvOpenCl ||
                    available.second == cv::dnn::DNN_TARGET_OPENCL;
                capabilities->openCvOpenClFp16 =
                    capabilities->openCvOpenClFp16 ||
                    available.second == cv::dnn::DNN_TARGET_OPENCL_FP16;
            }
        }
    } catch (...) {
        capabilities->openCvCuda = false;
        capabilities->openCvCudaFp16 = false;
        capabilities->openCvOpenCl = false;
        capabilities->openCvOpenClFp16 = false;
    }

    try {
        if (cv::ocl::haveOpenCL()) {
            cv::ocl::setUseOpenCL(true);
            capabilities->openClRuntime = cv::ocl::useOpenCL();
        }
    } catch (...) {
        capabilities->openClRuntime = false;
    }
}

QString cpuThreadDetail(const HardwareCapabilities& capabilities) {
    const int threads = std::clamp(capabilities.logicalProcessors, 1, 8);
    return QStringLiteral("OpenCV optimized CPU • %1 worker threads").arg(threads);
}

int cleanupOwnedTemp() {
    const QDir tempDirectory(QDir::tempPath());
    if (!tempDirectory.exists()) return 0;

    const QString currentDirectory = QStringLiteral("opb-ai-%1")
                                         .arg(QCoreApplication::applicationPid());
    const QDateTime cutoff = QDateTime::currentDateTime().addSecs(-24 * 60 * 60);
    const QRegularExpression ownedDirectoryPattern(QStringLiteral("^opb-ai-[0-9]+$"));
    int removed = 0;

    const QFileInfoList directories = tempDirectory.entryInfoList(
        QStringList{QStringLiteral("opb-ai-*")},
        QDir::Dirs | QDir::NoDotAndDotDot,
        QDir::Time);
    for (const QFileInfo& directory : directories) {
        if (directory.fileName() == currentDirectory ||
            !ownedDirectoryPattern.match(directory.fileName()).hasMatch() ||
            directory.isSymLink() || directory.lastModified() > cutoff) {
            continue;
        }
        if (QDir(directory.absoluteFilePath()).removeRecursively()) ++removed;
    }

    const QFileInfo launcherLog(tempDirectory.filePath(QStringLiteral("opb-ai-launcher-error.txt")));
    if (launcherLog.exists() && !launcherLog.isSymLink() && launcherLog.lastModified() <= cutoff) {
        if (QFile::remove(launcherLog.absoluteFilePath())) ++removed;
    }
    return removed;
}

QString applyProcessOptimization() {
#ifdef _WIN32
    if (SetPriorityClass(GetCurrentProcess(), ABOVE_NORMAL_PRIORITY_CLASS)) {
        return QStringLiteral("Process priority: Above normal");
    }
    return QStringLiteral("Process priority: Default");
#else
    return QStringLiteral("Process priority: Default");
#endif
}

void prepareOpenClCache() {
    if (qEnvironmentVariableIsEmpty("OPENCV_OCL4DNN_DISABLE_AUTO_TUNING")) {
        qputenv("OPENCV_OCL4DNN_DISABLE_AUTO_TUNING", "1");
    }
    const QString cachePath = QDir(QCoreApplication::applicationDirPath()).filePath(
        QStringLiteral("opencv-ocl-cache"));
    if (QDir().mkpath(cachePath)) {
        qputenv("OPENCV_OCL4DNN_CONFIG_PATH", cachePath.toUtf8());
    }
}

}  // namespace

HardwareInfo::HardwareInfo(QObject* parent)
    : QObject(parent), m_capabilities(scan()), m_configuration(select(m_capabilities)) {
    prepareOpenClCache();
    const int removedTempDirectories = cleanupOwnedTemp();
    m_optimizationSummary = QStringLiteral("%1 - stale OPB temp removed: %2 - OpenCL cache: preserved")
                                .arg(applyProcessOptimization())
                                .arg(removedTempDirectories);
}

HardwareCapabilities HardwareInfo::scan() {
    HardwareCapabilities capabilities;
    capabilities.cpuName = detectCpuName();
    capabilities.gpuName = detectGpuName();
    capabilities.logicalProcessors = std::clamp(QThread::idealThreadCount(), 1, 64);
    detectCudaDriver(&capabilities);
    detectOpenCvBackends(&capabilities);
    return capabilities;
}

InferenceConfiguration HardwareInfo::select(const HardwareCapabilities& capabilities) {
    InferenceConfiguration configuration;
    configuration.cpuThreads = std::clamp(capabilities.logicalProcessors, 1, 8);

    if (capabilities.cudaDriver && capabilities.openCvCuda) {
        configuration.backend = cv::dnn::DNN_BACKEND_CUDA;
        configuration.target = capabilities.openCvCudaFp16
            ? cv::dnn::DNN_TARGET_CUDA_FP16
            : cv::dnn::DNN_TARGET_CUDA;
        configuration.cpuThreads = 1;
        configuration.backendName = capabilities.openCvCudaFp16
            ? QStringLiteral("CUDA FP16")
            : QStringLiteral("CUDA");
        configuration.detail = QStringLiteral("CUDA device(s): %1 • OpenCV DNN CUDA backend")
                                   .arg(capabilities.cudaDevices);
        return configuration;
    }

    if (capabilities.openClRuntime && capabilities.openCvOpenCl) {
        configuration.backend = cv::dnn::DNN_BACKEND_OPENCV;
        configuration.target = capabilities.openCvOpenClFp16
            ? cv::dnn::DNN_TARGET_OPENCL_FP16
            : cv::dnn::DNN_TARGET_OPENCL;
        configuration.cpuThreads = 1;
        configuration.backendName = capabilities.openCvOpenClFp16
            ? QStringLiteral("OpenCL FP16")
            : QStringLiteral("OpenCL");
        configuration.detail = QStringLiteral("OpenCL accelerator: %1")
                                   .arg(capabilities.gpuName);
        return configuration;
    }

    configuration.backend = cv::dnn::DNN_BACKEND_OPENCV;
    configuration.target = cv::dnn::DNN_TARGET_CPU;
    configuration.backendName = QStringLiteral("OpenCV CPU");
    configuration.detail = cpuThreadDetail(capabilities);
    if (capabilities.cudaDriver && !capabilities.openCvCuda) {
        configuration.detail += QStringLiteral(" • CUDA driver found, native OpenCV CUDA backend unavailable");
    }
    return configuration;
}

InferenceConfiguration HardwareInfo::cpuFallback(const int logicalProcessors) {
    HardwareCapabilities capabilities;
    capabilities.cpuName = QStringLiteral("CPU fallback");
    capabilities.gpuName = QStringLiteral("GPU not selected");
    capabilities.logicalProcessors = std::max(logicalProcessors, 1);
    return select(capabilities);
}

QString HardwareInfo::summary() const {
    return QStringLiteral("CPU: %1 | GPU: %2 | Mode: %3")
        .arg(m_capabilities.cpuName, m_capabilities.gpuName, m_configuration.backendName);
}
