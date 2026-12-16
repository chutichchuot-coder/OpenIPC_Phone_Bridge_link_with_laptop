#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QCoreApplication>
#include <QDir>
#include <QDebug>

#include "BridgeReceiver.hpp"
#include "FrameProvider.hpp"
#include "PersonDetector.hpp"

int main(int argc, char* argv[]) {
    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("OpenIPC Phone Bridge Raw Receive"));
    QQuickStyle::setStyle(QStringLiteral("Fusion"));

    BridgeReceiver receiver;
    FrameProvider frameProvider;
    HardwareInfo hardware;
    const QString modelPath = QDir(QCoreApplication::applicationDirPath())
                                  .filePath("models/yolo11n.onnx");
    PersonDetector detector(modelPath, hardware.configuration());

    QObject::connect(&receiver, &BridgeReceiver::frameReady,
                     &detector, &PersonDetector::submit,
                     Qt::DirectConnection);
    QObject::connect(&detector, &PersonDetector::frameReady,
                     &app, [&frameProvider](const QImage& frame, int) {
                         frameProvider.setFrame(frame);
                     }, Qt::QueuedConnection);
    QObject::connect(&detector, &PersonDetector::error,
                     &app, [](const QString& message) {
                         qWarning().noquote() << message;
                     }, Qt::QueuedConnection);

    QQmlApplicationEngine engine;
    engine.addImageProvider("bridge", &frameProvider);
    engine.rootContext()->setContextProperty("bridge", &receiver);
    engine.rootContext()->setContextProperty("detector", &detector);
    engine.rootContext()->setContextProperty("hardware", &hardware);
    engine.loadFromModule("OpenIPCPhoneBridge", "Main");
    if (engine.rootObjects().isEmpty()) return 1;

    const int result = app.exec();
    detector.stop();
    receiver.stop();
    return result;
}
