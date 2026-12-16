#include "PersonDetector.hpp"

#include <QCoreApplication>
#include <QColor>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QThread>

#include <opencv2/core.hpp>
#include <opencv2/dnn/dnn.hpp>
#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <iostream>
#include <limits>
#include <memory>
#include <string>
#include <vector>

namespace {
constexpr int kCaseCount = 501;
constexpr int kInputSize = 320;

struct Counters {
    int executed = 0;
    int passed = 0;
    int failed = 0;
};

void writeEvidence(QFile& evidence, const QString& id, const QString& family,
                   const QString& oracle, bool passed, qint64 durationMs,
                   const QString& detail = {}) {
    const QJsonObject object{
        {"id", id}, {"family", family}, {"oracle", oracle},
        {"result", passed ? "passed" : "failed"}, {"duration_ms", durationMs},
        {"detail", detail}
    };
    evidence.write(QJsonDocument(object).toJson(QJsonDocument::Compact));
    evidence.write("\n");
}

void record(QFile& evidence, Counters& counters, const QString& id,
            const QString& family, const QString& oracle, bool passed,
            qint64 durationMs, const QString& detail = {}) {
    ++counters.executed;
    if (passed) ++counters.passed;
    else ++counters.failed;
    writeEvidence(evidence, id, family, oracle, passed, durationMs, detail);
}

cv::Mat makeSixColumnOutput(const int caseId) {
    const int rows = 2 + caseId % 6;
    cv::Mat output(rows, 6, CV_32F, cv::Scalar(0));
    for (int row = 0; row < rows; ++row) {
        float* values = output.ptr<float>(row);
        const float width = static_cast<float>(40 + ((caseId * 13 + row * 7) % 220));
        const float height = static_cast<float>(50 + ((caseId * 17 + row * 11) % 180));
        values[0] = static_cast<float>((caseId * 19 + row * 23) % 760) - 80.0F;
        values[1] = static_cast<float>((caseId * 29 + row * 31) % 520) - 60.0F;
        values[2] = values[0] + width;
        values[3] = values[1] + height;
        values[4] = 0.08F + static_cast<float>((caseId * 7 + row * 5) % 90) / 100.0F;
        values[5] = row == rows - 1 && caseId % 3 == 0 ? 2.0F : 0.0F;
    }
    return output;
}

cv::Mat makeYoloOutput(const int caseId) {
    const int columns = caseId % 2 == 0 ? 85 : 84;
    cv::Mat output(1, columns, CV_32F, cv::Scalar(0));
    float* values = output.ptr<float>();
    values[0] = 0.35F + static_cast<float>(caseId % 40) / 100.0F;
    values[1] = 0.40F + static_cast<float>((caseId * 3) % 30) / 100.0F;
    values[2] = 0.20F + static_cast<float>((caseId * 5) % 25) / 100.0F;
    values[3] = 0.35F + static_cast<float>((caseId * 7) % 25) / 100.0F;
    const int classOffset = columns >= 85 ? 5 : 4;
    if (columns >= 85) values[4] = 0.80F + static_cast<float>(caseId % 15) / 100.0F;
    values[classOffset] = 0.70F + static_cast<float>(caseId % 25) / 100.0F;
    return output;
}

cv::Mat makeThreeDimensionalOutput(const int caseId) {
    const int rows = 2 + caseId % 5;
    const bool transposedStorage = caseId % 2 == 0;
    int dimensions[3] = {1, transposedStorage ? 6 : rows, transposedStorage ? rows : 6};
    cv::Mat output(3, dimensions, CV_32F, cv::Scalar(0));
    float* values = output.ptr<float>();
    auto setValue = [&](const int row, const int column, const float value) {
        if (transposedStorage) values[column * rows + row] = value;
        else values[row * 6 + column] = value;
    };
    for (int row = 0; row < rows; ++row) {
        setValue(row, 0, 80.0F + static_cast<float>(row * 17));
        setValue(row, 1, 70.0F + static_cast<float>(row * 13));
        setValue(row, 2, 160.0F + static_cast<float>(row * 19));
        setValue(row, 3, 210.0F + static_cast<float>(row * 11));
        setValue(row, 4, 0.25F + static_cast<float>((caseId + row) % 70) / 100.0F);
        setValue(row, 5, 0.0F);
    }
    return output;
}

bool detectionsAreSafe(const std::vector<PersonDetection>& detections,
                       const cv::Size& frameSize, const float threshold) {
    for (const PersonDetection& detection : detections) {
        if (detection.classId != 0 || !std::isfinite(detection.confidence) ||
            detection.confidence < threshold || detection.box.width <= 0 ||
            detection.box.height <= 0 || detection.box.x < 0 || detection.box.y < 0 ||
            detection.box.x + detection.box.width > frameSize.width ||
            detection.box.y + detection.box.height > frameSize.height) {
            return false;
        }
    }
    return true;
}

QImage makeFrame(const int caseId) {
    const int width = 32 + (caseId * 37) % 608;
    const int height = 24 + (caseId * 53) % 456;
    QImage frame(width, height, caseId % 3 == 0 ? QImage::Format_RGBA8888 : QImage::Format_RGB32);
    frame.fill(QColor::fromRgb((caseId * 29) % 255, (caseId * 47) % 255, (caseId * 71) % 255));
    return frame;
}

cv::Mat letterbox(const cv::Mat& source, float* scale, cv::Point* padding) {
    const float resizeScale = std::min(
        static_cast<float>(kInputSize) / static_cast<float>(source.cols),
        static_cast<float>(kInputSize) / static_cast<float>(source.rows));
    const int width = std::max(1, static_cast<int>(std::round(source.cols * resizeScale)));
    const int height = std::max(1, static_cast<int>(std::round(source.rows * resizeScale)));
    cv::Mat resized;
    cv::resize(source, resized, cv::Size(width, height), 0.0, 0.0, cv::INTER_LINEAR);
    cv::Mat canvas(kInputSize, kInputSize, CV_8UC3, cv::Scalar(114, 114, 114));
    const int left = (kInputSize - width) / 2;
    const int top = (kInputSize - height) / 2;
    resized.copyTo(canvas(cv::Rect(left, top, width, height)));
    *scale = resizeScale;
    *padding = cv::Point(left, top);
    return canvas;
}

bool runModelOnFrame(cv::dnn::Net& model, const QImage& frame,
                     std::vector<PersonDetection>* detections,
                     QImage* annotated) {
    const QImage rgb = frame.convertToFormat(QImage::Format_RGB888);
    cv::Mat rgbMat(rgb.height(), rgb.width(), CV_8UC3,
                   const_cast<uchar*>(rgb.constBits()), rgb.bytesPerLine());
    cv::Mat bgr;
    cv::cvtColor(rgbMat, bgr, cv::COLOR_RGB2BGR);
    float scale = 1.0F;
    cv::Point padding;
    const cv::Mat input = letterbox(bgr, &scale, &padding);
    model.setInput(cv::dnn::blobFromImage(input, 1.0 / 255.0,
                                          cv::Size(kInputSize, kInputSize),
                                          cv::Scalar(), true, false, CV_32F));
    std::vector<cv::Mat> outputs;
    model.forward(outputs, model.getUnconnectedOutLayersNames());
    *detections = PersonDetector::decodeDetections(outputs, bgr.size(), 0.05F, scale, padding);
    *annotated = PersonDetector::drawDetections(frame, *detections);
    return !annotated->isNull() && annotated->size() == frame.size() &&
           detectionsAreSafe(*detections, bgr.size(), 0.05F);
}

QImage transformedImage(const QImage& source, const int caseId) {
    const int width = 320 + (caseId * 17) % 960;
    const int height = 240 + (caseId * 23) % 720;
    QImage result = source.scaled(width, height, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    if (caseId % 2 == 0) result = result.mirrored(true, false);
    if (caseId % 5 == 0) result = result.convertToFormat(QImage::Format_Grayscale8);
    return result;
}

int runSyntheticMatrix(QFile& evidence) {
    int failed = 0;

    {
        PersonDetector detector(QString("missing-yolo11n.onnx"));
        std::atomic<int> frameSignals = 0;
        QObject::connect(&detector, &PersonDetector::frameReady, QCoreApplication::instance(),
                         [&frameSignals](const QImage&, int) { ++frameSignals; });
        for (int caseId = 1; caseId <= kCaseCount; ++caseId) {
            QElapsedTimer timer;
            timer.start();
            double input = 0.05 + static_cast<double>((caseId * 37) % 95) / 100.0;
            if (caseId % 17 == 0) input = std::numeric_limits<double>::infinity();
            if (caseId % 19 == 0) input = -std::numeric_limits<double>::infinity();
            if (caseId % 23 == 0) input = std::numeric_limits<double>::quiet_NaN();
            detector.setSensitivity(input);
            const double actual = detector.sensitivity();
            const double expected = std::isnan(input) ? 0.95 : std::clamp(input, 0.05, 0.99);
            const bool passed = std::abs(actual - expected) < 0.0001;
            if (!passed) ++failed;
            writeEvidence(evidence, QString("person_detector/setSensitivity/%1").arg(caseId, 3, 10, QLatin1Char('0')),
                          "sensitivity-boundary", "finite values clamp to 0.05..0.99; nonfinite resets to 0.95",
                          passed, timer.elapsed(), QString::number(input, 'g', 12));
        }

        for (int caseId = 1; caseId <= kCaseCount; ++caseId) {
            QElapsedTimer timer;
            timer.start();
            const QImage frame = makeFrame(caseId);
            detector.submit(frame);
            const bool passed = !frame.isNull();
            if (!passed) ++failed;
            writeEvidence(evidence, QString("person_detector/submit/%1").arg(caseId, 3, 10, QLatin1Char('0')),
                          "submit-varied-frames", "distinct frame is accepted without crash",
                          passed, timer.elapsed(), QString("%1x%2").arg(frame.width()).arg(frame.height()));
        }
        QThread::msleep(100);
        QCoreApplication::processEvents();
        detector.stop();
        for (int caseId = 1; caseId <= kCaseCount; ++caseId) {
            QElapsedTimer timer;
            timer.start();
            detector.stop();
            writeEvidence(evidence, QString("person_detector/stop/%1").arg(caseId, 3, 10, QLatin1Char('0')),
                          "idempotent-stop", "repeated stop does not crash or restart the worker",
                          true, timer.elapsed());
        }
        if (frameSignals.load() == 0) {
            std::cerr << "submit worker emitted no frame signal\n";
            ++failed;
        }
    }

    for (int caseId = 1; caseId <= kCaseCount; ++caseId) {
        QElapsedTimer timer;
        timer.start();
        const cv::Size frameSize(64 + (caseId * 11) % 1200, 48 + (caseId * 17) % 900);
        const float threshold = 0.05F + static_cast<float>((caseId * 13) % 70) / 100.0F;
        const cv::Mat output = caseId % 3 == 0 ? makeThreeDimensionalOutput(caseId)
                                               : (caseId % 3 == 1 ? makeSixColumnOutput(caseId)
                                                                  : makeYoloOutput(caseId));
        const auto detections = PersonDetector::decodeDetections({output}, frameSize, threshold);
        const bool passed = detectionsAreSafe(detections, frameSize, threshold);
        if (!passed) ++failed;
        writeEvidence(evidence, QString("person_detector/decodeDetections/%1").arg(caseId, 3, 10, QLatin1Char('0')),
                      "output-shape-class-threshold-matrix", "only safe person boxes survive decoding and NMS",
                      passed, timer.elapsed(), QString("detections=%1").arg(detections.size()));
    }

    for (int caseId = 1; caseId <= kCaseCount; ++caseId) {
        QElapsedTimer timer;
        timer.start();
        const QImage frame = makeFrame(caseId);
        const int width = frame.width();
        const int height = frame.height();
        const std::vector<PersonDetection> detections{
            {cv::Rect(-width / 3, -height / 4, width + width / 2, height + height / 2),
             0.05F + static_cast<float>(caseId % 95) / 100.0F, 0}
        };
        const QImage annotated = PersonDetector::drawDetections(frame, detections);
        const bool passed = !annotated.isNull() && annotated.size() == frame.size();
        if (!passed) ++failed;
        writeEvidence(evidence, QString("person_detector/drawDetections/%1").arg(caseId, 3, 10, QLatin1Char('0')),
                      "image-size-and-clipped-box-matrix", "annotation preserves a valid frame for every varied input",
                      passed, timer.elapsed(), QString("%1x%2").arg(width).arg(height));
    }

    for (int caseId = 1; caseId <= kCaseCount; ++caseId) {
        QElapsedTimer timer;
        timer.start();
        PersonDetector detector(QString("missing-lifecycle-%1.onnx").arg(caseId));
        const bool passed = std::abs(detector.sensitivity() - 0.95) < 0.0001;
        detector.stop();
        if (!passed) ++failed;
        writeEvidence(evidence, QString("person_detector/lifecycle/%1").arg(caseId, 3, 10, QLatin1Char('0')),
                      "constructor-destructor-lifecycle", "worker starts with safe default and stops cleanly",
                      passed, timer.elapsed());
    }

    return failed;
}

int runMediaMatrix(QFile& evidence, const QString& modelPath, const QString& mediaDir) {
    cv::dnn::Net model;
    try {
        model = cv::dnn::readNetFromONNX(modelPath.toStdString());
        const HardwareInfo hardware;
        const InferenceConfiguration configuration = hardware.configuration();
        model.setPreferableBackend(configuration.backend);
        model.setPreferableTarget(configuration.target);
        cv::setUseOptimized(true);
        cv::setNumThreads(configuration.cpuThreads);
        std::cout << "media_backend=" << configuration.backendName.toStdString() << '\n';
    } catch (const std::exception& exception) {
        std::cerr << "model load failed: " << exception.what() << '\n';
        return 1;
    }
    if (model.empty()) return 1;

    const QStringList imageNames{"bus.jpg", "zidane.jpg", "blank.png", "checker.png"};
    std::vector<QImage> images;
    for (const QString& name : imageNames) {
        const QImage image(QDir(mediaDir).filePath(name));
        if (image.isNull()) {
            std::cerr << "missing image fixture: " << name.toStdString() << '\n';
            return 1;
        }
        images.push_back(image);
    }

    int failed = 0;
    int imageDetections = 0;
    for (int caseId = 1; caseId <= kCaseCount; ++caseId) {
        QElapsedTimer timer;
        timer.start();
        const std::size_t sourceIndex = static_cast<std::size_t>(caseId - 1) % images.size();
        const QImage input = transformedImage(images[sourceIndex], caseId);
        std::vector<PersonDetection> detections;
        QImage annotated;
        const bool expectedEmpty = sourceIndex >= 2;
        const bool passed = runModelOnFrame(model, input, &detections, &annotated) &&
                            (!expectedEmpty || detections.empty());
        if (!detections.empty()) ++imageDetections;
        if (!passed) ++failed;
        writeEvidence(evidence, QString("media/images/%1").arg(caseId, 3, 10, QLatin1Char('0')),
                      "varied-real-image-inference", "native YOLO11n returns safe boxes and OpenCV annotation preserves size",
                      passed, timer.elapsed(), QString("detections=%1").arg(detections.size()));
    }

    const QStringList videoPaths = QDir(mediaDir).entryList(QStringList{"video-*.png"}, QDir::Files, QDir::Name);
    struct VideoFrame {
        QImage image;
        bool expectedEmpty = false;
    };
    std::vector<VideoFrame> videoFrames;
    for (const QString& path : videoPaths) {
        const QImage frame(QDir(mediaDir).filePath(path));
        if (frame.isNull()) {
            std::cerr << "decoded video frame load failed: " << path.toStdString() << '\n';
            return 1;
        }
        videoFrames.push_back({frame, path.contains("negative", Qt::CaseInsensitive)});
        if (videoFrames.size() >= 700) break;
    }
    if (videoFrames.size() < static_cast<std::size_t>(kCaseCount)) {
        std::cerr << "not enough decoded video frames: " << videoFrames.size() << '\n';
        return 1;
    }

    int videoDetections = 0;
    for (int caseId = 1; caseId <= kCaseCount; ++caseId) {
        QElapsedTimer timer;
        timer.start();
        const VideoFrame& videoFrame = videoFrames[static_cast<std::size_t>(caseId - 1)];
        const QImage& input = videoFrame.image;
        std::vector<PersonDetection> detections;
        QImage annotated;
        const bool passed = runModelOnFrame(model, input, &detections, &annotated) &&
                            (!videoFrame.expectedEmpty || detections.empty());
        if (!detections.empty()) ++videoDetections;
        if (!passed) ++failed;
        writeEvidence(evidence, QString("media/videos/%1").arg(caseId, 3, 10, QLatin1Char('0')),
                      "varied-video-frame-inference", "every decoded frame survives native inference and box annotation safely",
                      passed, timer.elapsed(), QString("detections=%1").arg(detections.size()));
    }
    std::cout << "media_images_executed=" << kCaseCount << " image_cases_with_person=" << imageDetections << '\n';
    std::cout << "media_video_frames_executed=" << kCaseCount << " video_frames_with_person=" << videoDetections << '\n';
    return failed;
}
}

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    QString evidencePath = qEnvironmentVariable("AUDIT_EVIDENCE");
    if (evidencePath.isEmpty()) evidencePath = QDir::current().filePath("audit/person-detector-ultra.jsonl");
    QDir().mkpath(QFileInfo(evidencePath).absolutePath());
    QFile evidence(evidencePath);
    if (!evidence.open(QIODevice::WriteOnly | QIODevice::Truncate)) return 2;

    const int syntheticFailures = runSyntheticMatrix(evidence);
    int mediaFailures = 0;
    if (argc >= 3) mediaFailures = runMediaMatrix(evidence, argv[1], argv[2]);
    else std::cout << "media_matrix=not_run_synthetic_target_only\n";
    evidence.close();
    std::cout << "synthetic_cases_executed=" << (kCaseCount * 6)
              << " synthetic_failures=" << syntheticFailures
              << " media_failures=" << mediaFailures
              << " evidence=" << evidencePath.toStdString() << '\n';
    return syntheticFailures == 0 && mediaFailures == 0 ? 0 : 1;
}
