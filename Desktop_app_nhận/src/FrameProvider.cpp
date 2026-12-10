#include "FrameProvider.hpp"

#include <QMutexLocker>

FrameProvider::FrameProvider()
    : QQuickImageProvider(QQuickImageProvider::Image) {}

QImage FrameProvider::requestImage(const QString&, QSize* size, const QSize& requestedSize) {
    QMutexLocker locker(&m_mutex);
    if (m_frame.isNull()) return {};
    QImage image = m_frame;
    if (size) *size = image.size();
    if (requestedSize.width() > 0 && requestedSize.height() > 0) {
        image = image.scaled(requestedSize, Qt::KeepAspectRatio, Qt::FastTransformation);
    }
    return image;
}

void FrameProvider::setFrame(const QImage& frame) {
    {
        QMutexLocker locker(&m_mutex);
        m_frame = frame;
    }
}
