// A still of a video, to show in its bubble before it is played: whatever the
// network, from the file itself once it is here (few networks send one along,
// and many not even the video's size). Taken with FFmpeg's libraries on a
// worker thread, kept in the cache folder.
//
//   readonly property var still: (VideoPosters.revision, VideoPosters.of(path))
//   still.path, still.width, still.height; {} until it is there
#pragma once

#include <QHash>
#include <QObject>
#include <QSet>
#include <QThreadPool>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class VideoPosters : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    // goes up whenever one is ready, so bindings ask again
    Q_PROPERTY(int revision READ revision NOTIFY revisionChanged)

public:
    explicit VideoPosters(QObject *parent = nullptr);
    ~VideoPosters() override;

    int revision() const { return m_revision; }
    Q_INVOKABLE QVariantMap of(const QString &video);

Q_SIGNALS:
    void revisionChanged();

private:
    void make(const QString &video, const QString &still);

    // a video -> its still; {} for a file no picture could be got from
    QHash<QString, QVariantMap> m_known;
    QSet<QString> m_running;
    QThreadPool m_pool;
    int m_revision = 0;
};
