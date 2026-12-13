#include "PersonDetector.hpp"

#include <QMutexLocker>

#include <opencv2/dnn/dnn.hpp>
#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>

namespace {
constexpr int kInputSize = 320;
constexpr int kPersonClass = 0;

cv::Mat makeLetterboxed(const cv::Mat& source, float* scale, cv::Point* padding) {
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

float safeFloat(const float value) {
    return std::isfinite(value) ? value : 0.0F;
}

void appendCandidate(std::vector<cv::Rect>* boxes,
                     std::vector<float>* scores,
                     const cv::Rect& box,
                     const float score,
                     const cv::Size& frameSize,
                     const float confidenceThreshold) {
    if (score < confidenceThreshold || box.width <= 0 || box.height <= 0) return;
    const cv::Rect clipped = box & cv::Rect(0, 0, frameSize.width, frameSize.height);
    if (clipped.width <= 0 || clipped.height <= 0) return;
    boxes->push_back(clipped);
    scores->push_back(score);
}
}

PersonDetector::PersonDetector(QString modelPath, QObject* parent)
    : PersonDetector(std::move(modelPath),
                     HardwareInfo::cpuFallback(QThread::idealThreadCount()), parent) {}

PersonDetector::PersonDetector(QString modelPath, InferenceConfiguration configuration,
                               QObject* parent)
    : QObject(parent), m_modelPath(std::move(modelPath)),
      m_configuration(std::move(configuration)) {
    connect(&m_thread, &QThread::started, this, &PersonDetector::processLoop,
            Qt::DirectConnection);
    m_thread.start();
}

PersonDetector::~PersonDetector() {
    stop();
}

void PersonDetector::setSensitivity(const double value) {
    float candidate = static_cast<float>(value);
    if (std::isnan(candidate)) candidate = 0.95F;
    const float clamped = std::clamp(candidate, 0.05F, 0.99F);
    const float previous = m_sensitivity.exchange(clamped);
    if (std::abs(previous - clamped) > 0.0001F) emit sensitivityChanged();
}

void PersonDetector::setLegacySensitivity(const bool enabled) {
    const bool previous = m_legacySensitivity.exchange(enabled);
    if (previous != enabled) emit legacySensitivityChanged();
}

void PersonDetector::submit(const QImage& frame) {
    if (frame.isNull() || m_stopping.load()) return;
    QMutexLocker locker(&m_mutex);
    m_pendingFrame = frame;
    m_hasPendingFrame = true;
    m_wake.wakeOne();
}

void PersonDetector::stop() {
    if (m_stopping.exchange(true)) return;
    {
        QMutexLocker locker(&m_mutex);
        m_wake.wakeOne();
    }
    if (m_thread.isRunning()) {
        m_thread.quit();
        m_thread.wait(5000);
    }
}

std::vector<PersonDetection> PersonDetector::decodeDetections(
    const std::vector<cv::Mat>& outputs,
    const cv::Size& frameSize,
    const float confidenceThreshold,
    const float scale,
    const cv::Point padding) {
    std::vector<cv::Rect> boxes;
    std::vector<float> scores;

    for (const cv::Mat& output : outputs) {
        if (output.empty()) continue;
        cv::Mat rows;
        if (output.dims == 3) {
            const int first = output.size[1];
            const int second = output.size[2];
            if (first < second) {
                rows = cv::Mat(first, second, CV_32F, const_cast<float*>(output.ptr<float>())).t();
            } else {
                rows = cv::Mat(first, second, CV_32F, const_cast<float*>(output.ptr<float>()));
            }
        } else if (output.dims == 2) {
            rows = output;
        } else {
            continue;
        }

        for (int row = 0; row < rows.rows; ++row) {
            const float* values = rows.ptr<float>(row);
            const int columns = rows.cols;
            if (columns == 6) {
                const int classId = static_cast<int>(std::round(safeFloat(values[5])));
                if (classId != kPersonClass) continue;
                const float score = safeFloat(values[4]);
                if (score < confidenceThreshold) continue;
                const float x1 = values[0];
                const float y1 = values[1];
                const float x2 = values[2];
                const float y2 = values[3];
                const float maxCoordinate = std::max({std::abs(x1), std::abs(y1), std::abs(x2), std::abs(y2)});
                const float multiplier = maxCoordinate <= 1.5F ? static_cast<float>(kInputSize) : 1.0F;
                const float mappedX1 = (x1 * multiplier - static_cast<float>(padding.x)) / std::max(scale, 0.0001F);
                const float mappedY1 = (y1 * multiplier - static_cast<float>(padding.y)) / std::max(scale, 0.0001F);
                const float mappedX2 = (x2 * multiplier - static_cast<float>(padding.x)) / std::max(scale, 0.0001F);
                const float mappedY2 = (y2 * multiplier - static_cast<float>(padding.y)) / std::max(scale, 0.0001F);
                appendCandidate(&boxes, &scores,
                                cv::Rect(static_cast<int>(std::round(mappedX1)),
                                         static_cast<int>(std::round(mappedY1)),
                                         static_cast<int>(std::round(mappedX2 - mappedX1)),
                                         static_cast<int>(std::round(mappedY2 - mappedY1))),
                                score, frameSize, confidenceThreshold);
                continue;
            }
            if (columns < 5) continue;

            const bool hasObjectness = columns >= 85;
            const int classOffset = hasObjectness ? 5 : 4;
            const int classCount = columns - classOffset;
            if (classCount <= kPersonClass) continue;
            float personScore = safeFloat(values[classOffset + kPersonClass]);
            if (hasObjectness) personScore *= safeFloat(values[4]);
            if (personScore < confidenceThreshold) continue;

            const float centerX = values[0];
            const float centerY = values[1];
            const float width = values[2];
            const float height = values[3];
            const float multiplier = std::max({std::abs(centerX), std::abs(centerY),
                                               std::abs(width), std::abs(height)}) <= 1.5F
                                         ? static_cast<float>(kInputSize)
                                         : 1.0F;
            const float x1 = (centerX - width / 2.0F) * multiplier;
            const float y1 = (centerY - height / 2.0F) * multiplier;
            const float x2 = (centerX + width / 2.0F) * multiplier;
            const float y2 = (centerY + height / 2.0F) * multiplier;
            const float mappedX1 = (x1 - static_cast<float>(padding.x)) / std::max(scale, 0.0001F);
            const float mappedY1 = (y1 - static_cast<float>(padding.y)) / std::max(scale, 0.0001F);
            const float mappedX2 = (x2 - static_cast<float>(padding.x)) / std::max(scale, 0.0001F);
            const float mappedY2 = (y2 - static_cast<float>(padding.y)) / std::max(scale, 0.0001F);
            appendCandidate(&boxes, &scores,
                            cv::Rect(static_cast<int>(std::round(mappedX1)),
                                     static_cast<int>(std::round(mappedY1)),
                                     static_cast<int>(std::round(mappedX2 - mappedX1)),
                                     static_cast<int>(std::round(mappedY2 - mappedY1))),
                            personScore, frameSize, confidenceThreshold);
        }
    }

    std::vector<int> indices;
    // Candidates were already filtered with the inclusive `score >= threshold` rule above.
    // Use zero here so OpenCV's internal strict score comparison cannot discard an exact-boundary hit.
    cv::dnn::NMSBoxes(boxes, scores, 0.0F, 0.45F, indices);
    std::vector<PersonDetection> result;
    result.reserve(indices.size());
    for (const int index : indices) {
        result.push_back({boxes[index], scores[index], kPersonClass});
    }
    return result;
}

QImage PersonDetector::drawDetections(const QImage& frame,
                                      const std::vector<PersonDetection>& detections) {
    if (frame.isNull()) return {};
    const QImage rgb = frame.convertToFormat(QImage::Format_RGB888);
    cv::Mat rgbMat(rgb.height(), rgb.width(), CV_8UC3,
                   const_cast<uchar*>(rgb.constBits()), rgb.bytesPerLine());
    cv::Mat bgr;
    cv::cvtColor(rgbMat, bgr, cv::COLOR_RGB2BGR);
    for (const PersonDetection& detection : detections) {
        cv::rectangle(bgr, detection.box, cv::Scalar(40, 220, 80), 3, cv::LINE_AA);
        const std::string label = "person " + cv::format("%.2f", detection.confidence);
        const int labelY = std::max(detection.box.y - 10, 24);
        cv::putText(bgr, label, cv::Point(detection.box.x, labelY),
                    cv::FONT_HERSHEY_SIMPLEX, 0.75, cv::Scalar(40, 220, 80), 2, cv::LINE_AA);
    }
    cv::Mat outputRgb;
    cv::cvtColor(bgr, outputRgb, cv::COLOR_BGR2RGB);
    return QImage(outputRgb.data, outputRgb.cols, outputRgb.rows,
                  static_cast<int>(outputRgb.step), QImage::Format_RGB888).copy();
}

void PersonDetector::processLoop() {
    cv::dnn::Net model;
    bool modelReady = false;
    std::vector<std::string> outputNames;
    try {
        model = cv::dnn::readNetFromONNX(m_modelPath.toStdString());
        model.setPreferableBackend(m_configuration.backend);
        model.setPreferableTarget(m_configuration.target);
        cv::setUseOptimized(true);
        cv::setNumThreads(m_configuration.cpuThreads);
        outputNames = model.getUnconnectedOutLayersNames();
        modelReady = !model.empty();
    } catch (const std::exception& exception) {
        emit error(QString("YOLO11n load failed: %1").arg(exception.what()));
    } catch (...) {
        emit error("YOLO11n load failed");
    }
    if (!modelReady) emit error(QString("YOLO11n model not found or invalid: %1").arg(m_modelPath));

    while (!m_stopping.load()) {
        QImage frame;
        {
            QMutexLocker locker(&m_mutex);
            while (!m_hasPendingFrame && !m_stopping.load()) m_wake.wait(&m_mutex);
            if (m_stopping.load()) break;
            frame = std::move(m_pendingFrame);
            m_pendingFrame = {};
            m_hasPendingFrame = false;
        }

        if (!modelReady) {
            emit frameReady(frame, 0);
            continue;
        }

        try {
            const QImage rgb = frame.convertToFormat(QImage::Format_RGB888);
            cv::Mat rgbMat(rgb.height(), rgb.width(), CV_8UC3,
                           const_cast<uchar*>(rgb.constBits()), rgb.bytesPerLine());
            cv::Mat bgr;
            cv::cvtColor(rgbMat, bgr, cv::COLOR_RGB2BGR);
            float scale = 1.0F;
            cv::Point padding;
            const cv::Mat input = makeLetterboxed(bgr, &scale, &padding);
            const cv::Mat blob = cv::dnn::blobFromImage(input, 1.0 / 255.0,
                                                        cv::Size(kInputSize, kInputSize),
                                                        cv::Scalar(), true, false, CV_32F);
            model.setInput(blob);
            std::vector<cv::Mat> outputs;
            model.forward(outputs, outputNames);
            const float sliderValue = m_sensitivity.load();
            const float confidenceThreshold = m_legacySensitivity.load()
                                                  ? 1.0F - sliderValue
                                                  : sliderValue;
            const auto detections = decodeDetections(outputs, bgr.size(), confidenceThreshold, scale, padding);
            emit frameReady(drawDetections(frame, detections), static_cast<int>(detections.size()));
        } catch (const std::exception& exception) {
            emit error(QString("YOLO11n inference failed: %1").arg(exception.what()));
            emit frameReady(frame, 0);
            modelReady = false;
        } catch (...) {
            emit error("YOLO11n inference failed");
            emit frameReady(frame, 0);
            modelReady = false;
        }
    }
}
