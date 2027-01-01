// Sending files: each one is prepared to the chosen quality before it goes to
// whatevrd's send_media, which sends whatever file it gets as it is.
//
//   Standard  photos up to ~4 MP (JPEG), videos up to 720p (H.264/AAC, MP4)
//   HD        photos up to ~12 MP (JPEG), videos up to 1080p
//   Original  files as they are; a video only moved into an MP4 container
//
// A photo already within the limit, in a format WhatsApp shows (JPEG, PNG,
// WebP), and an MP4 video with H.264 already within the limit, go untouched.
// Videos go through FFmpeg's libraries (media.h) with a hardware encoder when
// one works (NVENC, AMF, QSV, VA-API, MediaCodec), libx264 otherwise. "Send as a file" skips all of it.
// What a network says is too much for it (Instagram: 25 MB) is made smaller in
// Standard and HD, a video by a rate that fits its length, down to SD; what
// does not fit even so is not sent but told of (tooLarge), to go as a link.
#pragma once

#include <QHash>
#include <QObject>
#include <QSize>
#include <QQmlEngine>
#include <QStringList>
#include <QVariantMap>

#include <atomic>
#include <memory>

class Outbox : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    // chat id -> {name, fraction (0-1, -1 unknown), index, count}
    Q_PROPERTY(QVariantMap preparing READ preparing NOTIFY preparingChanged)
    // the video encoders that work here, in the order they are tried:
    // "NVENC", "AMF", "QSV", "VA-API", "MediaCodec", "x264" ("OpenH264"); empty with no
    // H.264 encoder at all
    Q_PROPERTY(QStringList videoEncoders READ videoEncoders NOTIFY videoEncodersChanged)
    Q_PROPERTY(bool videoEncodersProbed READ videoEncodersProbed NOTIFY videoEncodersChanged)
    // path -> seconds (0: not known), of those asked for
    Q_PROPERTY(QVariantMap lengths READ lengths NOTIFY lengthsChanged)

public:
    enum Quality { Standard = 0, High = 1, Original = 2 };
    Q_ENUM(Quality)

    explicit Outbox(QObject *parent = nullptr);
    ~Outbox() override;

    QVariantMap preparing() const { return m_preparing; }
    QStringList videoEncoders() const;
    bool videoEncodersProbed() const;
    QVariantMap lengths() const { return m_lengths; }

    // a video's length, looked up in the background, into lengths
    Q_INVOKABLE void askLength(const QString &path);
    // a video that long can't be made to fit into maxSize bytes, not in SD
    Q_INVOKABLE bool tooLong(double maxSize, double seconds) const;
    // caption and replyTo go with the first file. together: photos and videos
    // as albums, of ten at most (Telegram's limit)
    Q_INVOKABLE void send(const QString &chatId, const QStringList &paths, const QString &caption,
                          const QString &replyTo, bool asDocument, int quality, bool together);
    // drops a chat's files still waiting or being prepared
    Q_INVOKABLE void cancel(const QString &chatId);
    // finds the video encoder in the background (for the settings page)
    Q_INVOKABLE void probeVideoEncoder();

Q_SIGNALS:
    void preparingChanged();
    void videoEncodersChanged();
    void failed(const QString &chatId, const QString &message);
    void lengthsChanged();
    // not sent: larger than the chat's network takes (maxSize bytes)
    void tooLarge(const QString &chatId, const QString &path, const QString &caption, const QString &replyTo, double maxSize);

private:
    struct Item {
        QString chatId;
        QString path;
        QString caption;
        QString replyTo;
        bool asDocument = false;
        int quality = Standard;
        int index = 0;
        int count = 1;
        qint64 maxSize = 0;     // bytes the network takes; 0: not known
        int album = 0;          // of the same number: one album; 0: none
        bool lastOfAlbum = false;
    };
    struct Prepared {
        QString path;     // what to send
        bool temp = false; // ours to delete once sent
        QString error;
        QSize size{0, 0}; // as it is seen, 0x0: not known
    };

    void next();
    void start(const Item &item);
    void finished(const Item &item, const Prepared &prepared);
    void sendAlbum(const Item &last);
    void dropAlbum(int album);
    void setProgress(const QString &chatId, const QVariantMap &state);

    // run on a worker thread
    static Prepared prepare(const Item &item, const QString &tempDir, const std::atomic_bool &cancelled,
                            const std::function<void(double)> &progress);
    static Prepared prepareImage(const Item &item, const QString &mime, const QString &tempDir);
    static Prepared prepareVideo(const Item &item, const QString &tempDir, const std::atomic_bool &cancelled,
                                 const std::function<void(double)> &progress);

    QList<Item> m_queue;
    int m_lastAlbum = 0;
    // an album's files prepared so far, and the caption and reply it goes with
    struct Album {
        QList<Prepared> files;
        QString caption;
        QString replyTo;
    };
    QHash<int, Album> m_albums;
    bool m_busy = false;
    std::shared_ptr<std::atomic_bool> m_cancel; // the item being prepared
    QString m_current;                          // its chat
    QVariantMap m_preparing;
    QVariantMap m_lengths;
    QString m_tempDir;
};
