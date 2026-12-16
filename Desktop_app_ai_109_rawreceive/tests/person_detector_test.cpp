#include "PersonDetector.hpp"

#include <QCoreApplication>
#include <QImage>

#include <opencv2/core.hpp>
#include <opencv2/dnn/dnn.hpp>
#include <opencv2/imgproc.hpp>

#include <cmath>
#include <iostream>
#include <string>

namespace {
int fail(const char* message) {
    std::cerr << message << '\n';
    return 1;
}
}

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    PersonDetector detector(QString("missing-yolo11n.onnx"));
    if (std::abs(detector.sensitivity() - 0.95) > 0.0001) {
        return fail("default sensitivity is not 95 percent");
    }
    detector.setSensitivity(0.99);
    if (std::abs(detector.sensitivity() - 0.99) > 0.0001) {
        return fail("manual sensitivity increase failed");
    }
    detector.setSensitivity(-1.0);
    if (std::abs(detector.sensitivity() - 0.05) > 0.0001) {
        return fail("manual sensitivity clamp failed");
    }
    if (detector.legacySensitivity()) {
        return fail("new sensitivity mode should be the default");
    }
    detector.setLegacySensitivity(true);
    if (!detector.legacySensitivity()) {
        return fail("legacy sensitivity mode toggle failed");
    }
    detector.setLegacySensitivity(false);
    if (detector.legacySensitivity()) {
        return fail("new sensitivity mode toggle failed");
    }
    detector.stop();

    const cv::Size frameSize(640, 360);

    cv::Mat output(3, 6, CV_32F, cv::Scalar(0));
    float* values = output.ptr<float>();
    values[0] = 100.0F; values[1] = 80.0F; values[2] = 240.0F; values[3] = 300.0F; values[4] = 0.90F; values[5] = 0.0F;
    values += 6;
    values[0] = 20.0F; values[1] = 20.0F; values[2] = 100.0F; values[3] = 100.0F; values[4] = 0.99F; values[5] = 2.0F;
    values += 6;
    values[0] = 0.0F; values[1] = 0.0F; values[2] = 4.0F; values[3] = 4.0F; values[4] = 0.10F; values[5] = 0.0F;

    const auto detections = PersonDetector::decodeDetections(
        {output}, frameSize, 0.35F);
    if (detections.size() != 1) return fail("person-only filtering failed");
    if (detections.front().classId != 0 || detections.front().confidence < 0.89F) {
        return fail("person confidence/class mapping failed");
    }
    if (detections.front().box.x < 0 || detections.front().box.y < 0) {
        return fail("box clipping failed");
    }

    if (PersonDetector::decodeDetections({output}, frameSize, 0.60F).size() != 1) {
        return fail("60 percent confidence threshold should keep the 90 percent person");
    }
    if (PersonDetector::decodeDetections({output}, frameSize, 0.90F).size() != 1) {
        return fail("confidence equal to threshold should keep the person");
    }
    if (!PersonDetector::decodeDetections({output}, frameSize, 0.95F).empty()) {
        return fail("95 percent confidence threshold should reject the 90 percent person");
    }

    const QImage blank(640, 360, QImage::Format_RGB888);
    const QImage annotated = PersonDetector::drawDetections(blank, detections);
    if (annotated.isNull() || annotated.size() != blank.size()) {
        return fail("OpenCV annotation output failed");
    }

    if (argc >= 3) {
        const HardwareInfo hardware;
        const InferenceConfiguration configuration = hardware.configuration();
        cv::dnn::Net model = cv::dnn::readNetFromONNX(argv[1]);
        if (model.empty()) return fail("native ONNX model load failed");
        const QImage sample(argv[2]);
        if (sample.isNull()) return fail("sample image load failed");
        const QImage resized = sample.convertToFormat(QImage::Format_RGB888)
                                   .scaled(320, 320, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        cv::Mat rgb(resized.height(), resized.width(), CV_8UC3,
                    const_cast<uchar*>(resized.constBits()), resized.bytesPerLine());
        cv::Mat bgr;
        cv::cvtColor(rgb, bgr, cv::COLOR_RGB2BGR);
        model.setPreferableBackend(configuration.backend);
        model.setPreferableTarget(configuration.target);
        model.setInput(cv::dnn::blobFromImage(bgr, 1.0 / 255.0,
                                              cv::Size(320, 320), cv::Scalar(), true, false, CV_32F));
        std::vector<cv::Mat> outputs;
        model.forward(outputs, model.getUnconnectedOutLayersNames());
        const auto realDetections = PersonDetector::decodeDetections(
            outputs, bgr.size(), 0.25F);
        if (realDetections.empty()) return fail("native YOLO11n did not detect person in bus fixture");
        std::cout << "native_person_detections=" << realDetections.size() << '\n';
        std::cout << "native_backend=" << configuration.backendName.toStdString() << '\n';
    }
    return 0;
}
