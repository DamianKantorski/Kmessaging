#include "movingpicture.h"

#include <QCoreApplication>
#include <QImageReader>
#include <QPointer>
#include <QQuickWindow>
#include <QSGImageNode>
#include <QThread>
#include <QThreadPool>

#include <algorithm>
#include <utility>

// used by one job at a time
struct MovingPicture::Decoder {
    QString path;
    QSize box;
    bool crop = false;
    std::unique_ptr<QImageReader> reader;
    int left = -1; // times it still plays; -1: for ever
    bool begun = false;

    bool begin()
    {
        reader = std::make_unique<QImageReader>(path);
        const QSize size = reader->size();
        if (size.isValid() && box.isValid() && !box.isEmpty()) {
            const QSize to = size.scaled(box, crop ? Qt::KeepAspectRatioByExpanding : Qt::KeepAspectRatio);
            if (to.width() < size.width() && !to.isEmpty())
                reader->setScaledSize(to);
        }
        if (!begun) {
            left = reader->loopCount();
            begun = true;
        }
        return reader->canRead();
    }

    Frame next()
    {
        Frame f;
        if (!reader && !begin())
            return {{}, 0, true};
        f.image = reader->read();
        if (f.image.isNull()) {
            // the end: from the first one again
            if (left == 0 || !begin())
                return {{}, 0, true};
            if (left > 0)
                --left;
            f.image = reader->read();
            if (f.image.isNull())
                return {{}, 0, true};
        }
        // (as browsers do with a frame said to take no time)
        f.delay = reader->nextImageDelay();
        if (f.delay < 11)
            f.delay = reader->supportsAnimation() ? 100 : 0;
        f.last = !reader->supportsAnimation() || reader->imageCount() == 1;
        // what the scene graph takes as it is
        const QImage::Format want = f.image.hasAlphaChannel() ? QImage::Format_RGBA8888_Premultiplied : QImage::Format_RGBX8888;
        if (f.image.format() != want)
            f.image.convertTo(want);
        return f;
    }
};

namespace
{
QThreadPool &pool()
{
    static QThreadPool *p = [] {
        auto *made = new QThreadPool(QCoreApplication::instance());
        made->setMaxThreadCount(std::clamp(QThread::idealThreadCount() / 2, 1, 3));
        made->setThreadPriority(QThread::LowPriority);
        return made;
    }();
    return *p;
}
}

MovingPicture::MovingPicture(QQuickItem *parent)
    : QQuickItem(parent)
{
    setFlag(ItemHasContents);
    m_timer.setSingleShot(true);
    m_timer.setTimerType(Qt::PreciseTimer);
    connect(&m_timer, &QTimer::timeout, this, &MovingPicture::showNext);
}

MovingPicture::~MovingPicture() = default;

void MovingPicture::setSource(const QUrl &source)
{
    if (m_source == source)
        return;
    m_source = source;
    // (nothing of the old one until the new is here)
    const bool seen = ready();
    m_image = {};
    if (seen) {
        update();
        Q_EMIT readyChanged();
    }
    Q_EMIT sourceChanged();
    restart();
}

void MovingPicture::setSourceSize(const QSize &size)
{
    if (m_sourceSize == size)
        return;
    m_sourceSize = size;
    Q_EMIT sourceSizeChanged();
    restart();
}

void MovingPicture::setCrop(bool on)
{
    if (m_crop == on)
        return;
    m_crop = on;
    Q_EMIT cropChanged();
    restart();
}

void MovingPicture::setPlaying(bool on)
{
    if (m_playing == on)
        return;
    m_playing = on;
    Q_EMIT playingChanged();
    if (on)
        goOn();
    else
        m_timer.stop();
}

void MovingPicture::componentComplete()
{
    QQuickItem::componentComplete();
    restart();
}

void MovingPicture::restart()
{
    if (!isComponentComplete())
        return;
    // (a job still at work on the old one keeps it, and its frame is dropped)
    m_decoder.reset();
    m_timer.stop();
    m_asked = m_hasNext = m_ended = false;
    m_next = {};
    m_due = {};
    const QString path = m_source.isLocalFile() ? m_source.toLocalFile()
        : m_source.scheme() == QLatin1String("qrc") ? QLatin1Char(':') + m_source.path() : QString();
    if (path.isEmpty())
        return;
    m_decoder = std::make_shared<Decoder>();
    m_decoder->path = path;
    m_decoder->box = m_sourceSize;
    m_decoder->crop = m_crop;
    ask();
}

void MovingPicture::ask()
{
    if (m_asked || m_hasNext || m_ended || !m_decoder)
        return;
    m_asked = true;
    pool().start([decoder = m_decoder, self = QPointer<MovingPicture>(this)] {
        const Frame f = decoder->next();
        // (the pointer is only looked at on the thread it belongs to)
        QMetaObject::invokeMethod(QCoreApplication::instance(), [decoder, self, f] {
            if (self && self->m_decoder == decoder)
                self->arrived(f);
        }, Qt::QueuedConnection);
    });
}

void MovingPicture::arrived(const Frame &frame)
{
    m_asked = false;
    if (frame.image.isNull()) {
        m_ended = true;
        return;
    }
    m_next = frame;
    m_hasNext = true;
    if (!ready())
        showNext();
    else
        goOn();
}

// the one that waits, when its time has come
void MovingPicture::goOn()
{
    if (!m_playing)
        return;
    if (m_hasNext)
        m_timer.start(int(std::max<qint64>(0, m_due.remainingTime())));
    else
        ask();
}

void MovingPicture::showNext()
{
    if (!m_hasNext)
        return;
    const bool first = !ready();
    m_image = std::exchange(m_next.image, {});
    m_hasNext = false;
    m_fresh = true;
    m_ended = m_next.last;
    m_due.setRemainingTime(m_next.delay, Qt::PreciseTimer);
    update();
    if (first)
        Q_EMIT readyChanged();
    if (m_playing)
        ask();
}

void MovingPicture::geometryChange(const QRectF &now, const QRectF &before)
{
    QQuickItem::geometryChange(now, before);
    update();
}

QSGNode *MovingPicture::updatePaintNode(QSGNode *old, UpdatePaintNodeData *)
{
    auto *node = static_cast<QSGImageNode *>(old);
    if (m_image.isNull() || width() <= 0 || height() <= 0) {
        delete node;
        m_fresh = true;
        return nullptr;
    }
    if (!node) {
        node = window()->createImageNode();
        node->setOwnsTexture(true);
        node->setFiltering(QSGTexture::Linear);
        m_fresh = true;
    }
    if (m_fresh) {
        node->setTexture(window()->createTextureFromImage(m_image, m_image.hasAlphaChannel() ? QQuickWindow::TextureHasAlphaChannel : QQuickWindow::CreateTextureOptions()));
        m_fresh = false;
    }
    const QSizeF picture = m_image.size();
    if (m_crop) {
        const QSizeF part = size().scaled(picture, Qt::KeepAspectRatio);
        node->setSourceRect(QRectF(QPointF((picture.width() - part.width()) / 2, (picture.height() - part.height()) / 2), part));
        node->setRect(boundingRect());
    } else {
        const QSizeF to = picture.scaled(size(), Qt::KeepAspectRatio);
        node->setSourceRect(QRectF(QPointF(), picture));
        node->setRect(QRectF(QPointF((width() - to.width()) / 2, (height() - to.height()) / 2), to));
    }
    return node;
}
