#pragma once

#include <QImage>
#include <QMutex>
#include <QQuickImageProvider>

class FrameProvider final : public QQuickImageProvider {
public:
    FrameProvider();

    QImage requestImage(const QString& id, QSize* size, const QSize& requestedSize) override;
    void setFrame(const QImage& frame);

private:
    mutable QMutex m_mutex;
    QImage m_frame;
};
