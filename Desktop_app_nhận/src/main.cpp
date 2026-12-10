#include "BridgeReceiver.hpp"
#include "FrameProvider.hpp"

#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>

int main(int argc, char* argv[]) {
    QGuiApplication app(argc, argv);

    BridgeReceiver receiver;
    auto* frameProvider = new FrameProvider;
    QQmlApplicationEngine engine;
    engine.addImageProvider("bridge", frameProvider);
    engine.rootContext()->setContextProperty("bridge", &receiver);
    QObject::connect(&receiver, &BridgeReceiver::frameReady,
                     &receiver, [frameProvider](const QImage& frame) {
                         frameProvider->setFrame(frame);
                     });
    engine.loadFromModule("OpenIPCPhoneBridge", "Main");
    if (engine.rootObjects().isEmpty()) return 1;
    return app.exec();
}
