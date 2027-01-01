// An animated picture (WebP, GIF) whose frames are decoded on worker threads.
// Qt's AnimatedImage decodes each on the GUI thread as its turn comes: on a
// phone a sticker on show takes from every scrolled frame.
//
// One frame is ready ahead and no more are kept, as with AnimatedImage's
// cache: false; each is decoded at the size it is drawn at.
#pragma once

#include <QDeadlineTimer>
#include <QImage>
#include <QQuickItem>
#include <QTimer>
#include <QUrl>

#include <memory>

class MovingPicture : public QQuickItem
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(QUrl source READ source WRITE setSource NOTIFY sourceChanged)
    // no larger than this, its shape kept
    Q_PROPERTY(QSize sourceSize READ sourceSize WRITE setSourceSize NOTIFY sourceSizeChanged)
    // fills the item, what is over cut off; otherwise all of it is seen
    Q_PROPERTY(bool crop READ crop WRITE setCrop NOTIFY cropChanged)
    // otherwise it stays at the frame it shows (the first, when it never played)
    Q_PROPERTY(bool playing READ playing WRITE setPlaying NOTIFY playingChanged)
    // there is a frame to see
    Q_PROPERTY(bool ready READ ready NOTIFY readyChanged)

public:
    explicit MovingPicture(QQuickItem *parent = nullptr);
    ~MovingPicture() override;

    QUrl source() const { return m_source; }
    void setSource(const QUrl &source);
    QSize sourceSize() const { return m_sourceSize; }
    void setSourceSize(const QSize &size);
    bool crop() const { return m_crop; }
    void setCrop(bool on);
    bool playing() const { return m_playing; }
    void setPlaying(bool on);
    bool ready() const { return !m_image.isNull(); }

    struct Frame {
        QImage image;
        int delay = 0;     // how long it stays, ms
        bool last = false; // nothing comes after it
    };

Q_SIGNALS:
    void sourceChanged();
    void sourceSizeChanged();
    void cropChanged();
    void playingChanged();
    void readyChanged();

protected:
    QSGNode *updatePaintNode(QSGNode *old, UpdatePaintNodeData *) override;
    void geometryChange(const QRectF &now, const QRectF &before) override;
    void componentComplete() override;

private:
    struct Decoder;

    void restart();
    void ask();
    void arrived(const Frame &frame);
    void showNext();
    void goOn();

    QUrl m_source;
    QSize m_sourceSize;
    bool m_crop = false;
    bool m_playing = true;
    std::shared_ptr<Decoder> m_decoder;
    bool m_asked = false;     // a frame is being decoded
    bool m_hasNext = false;
    Frame m_next;
    QImage m_image;           // on show
    bool m_fresh = false;     // not yet a texture
    bool m_ended = false;
    QDeadlineTimer m_due;     // when the one on show has had its time
    QTimer m_timer;
};
