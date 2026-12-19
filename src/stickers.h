// Animated stickers in a form QML can play.
//
// Telegram's come as Lottie (.tgs: gzipped JSON) or as WebM video, often with
// an alpha channel. A Lottie one is unpacked to plain JSON for Qt Lottie; a
// WebM one is turned once by FFmpeg's libraries (media.h) into an animated WebP (alpha kept, at
// most 320 px), which AnimatedImage plays like WhatsApp's own. Both are kept
// in the cache (cache/stickers), keyed by the source file.
//
// QML: Stickers.lottieUrl(path), Stickers.animatedUrl(path); the second is
// empty until the conversion is done, then changed(path) fires.
#pragma once

#include <QHash>
#include <QObject>
#include <QQmlEngine>
#include <QSet>
#include <QStringList>

class Stickers : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // Qt Lottie draws Telegram's stickers whole: from Qt 6.10 (6.8, as in
    // Debian 13 and the AppImage, lacks their precomp and null layers and
    // draws scraps); without it the still picture stays
    Q_PROPERTY(bool lottiePlays READ lottiePlays CONSTANT)

public:
    static bool lottiePlays();
    explicit Stickers(QObject *parent = nullptr);

    // file url of the unpacked JSON of a .tgs, "" when it can't be read
    Q_INVOKABLE QString lottieUrl(const QString &path);
    // file url of something AnimatedImage plays: the file itself for an
    // animated WebP or GIF, the converted copy of a WebM ("" until ready)
    Q_INVOKABLE QString animatedUrl(const QString &path);

Q_SIGNALS:
    void changed(const QString &path);

private:
    QString cached(const QString &path, const QString &ext) const;
    void startNext();
    void converted(const QString &src, bool ok, const QString &error);

    QStringList m_queue;
    QSet<QString> m_failed;
    QHash<QString, int> m_tries;
    // being converted right now
    QSet<QString> m_busy;
    int m_running = 0;
};
