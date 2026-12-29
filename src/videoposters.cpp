#include "videoposters.h"

#include "media.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QPointer>
#include <QSaveFile>
#include <QStandardPaths>

using namespace Qt::StringLiterals;

namespace {
// as large as a bubble shows it, on a screen of high density too
constexpr int kSide = 960;
// one on disk older than this goes at the next start (made again if needed)
constexpr int kKeepDays = 60;

QString folder()
{
    static const QString dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + u"/videostills"_s;
    return dir;
}

QVariantMap described(const QString &still)
{
    const QSize s = QImageReader(still).size();
    if (!s.isValid())
        return {};
    return {{u"path"_s, still}, {u"width"_s, s.width()}, {u"height"_s, s.height()}};
}
}

VideoPosters::VideoPosters(QObject *parent)
    : QObject(parent)
{
    // one at a time: decoding takes several cores by itself
    m_pool.setMaxThreadCount(1);
    m_pool.start([] {
        const QDateTime old = QDateTime::currentDateTime().addDays(-kKeepDays);
        QDirIterator it(folder(), QDir::Files);
        while (it.hasNext()) {
            const QFileInfo fi(it.next());
            if (fi.lastModified() < old)
                QFile::remove(fi.filePath());
        }
    });
}

VideoPosters::~VideoPosters()
{
    m_pool.clear();
    m_pool.waitForDone();
}

QVariantMap VideoPosters::of(const QString &video)
{
    if (video.isEmpty() || m_running.contains(video))
        return {};
    if (const auto it = m_known.constFind(video); it != m_known.cend()
        && (it->isEmpty() || QFileInfo::exists(it->value(u"path"_s).toString())))
        return *it;
    const QFileInfo fi(video);
    if (!fi.isFile())
        return {};
    const QString key = u"%1|%2|%3"_s.arg(video).arg(fi.size()).arg(fi.lastModified().toMSecsSinceEpoch());
    const QString still = folder() + u'/'
        + QString::fromLatin1(QCryptographicHash::hash(key.toUtf8(), QCryptographicHash::Sha1).toHex()) + u".jpg"_s;
    if (const QVariantMap m = described(still); !m.isEmpty()) {
        m_known.insert(video, m);
        return m;
    }
    make(video, still);
    return {};
}

void VideoPosters::make(const QString &video, const QString &still)
{
    m_running.insert(video);
    m_pool.start([self = QPointer<VideoPosters>(this), video, still] {
        QVariantMap made;
        const QImage frame = media::stillOf(video, kSide);
        if (!frame.isNull() && QDir().mkpath(folder())) {
            QSaveFile out(still);
            if (out.open(QIODevice::WriteOnly) && frame.save(&out, "JPG", 85) && out.commit())
                made = described(still);
        }
        QMetaObject::invokeMethod(qApp, [self, video, made] {
            if (!self)
                return;
            self->m_running.remove(video);
            // (none could be made: not tried again until the next start)
            self->m_known.insert(video, made);
            ++self->m_revision;
            Q_EMIT self->revisionChanged();
        });
    });
}
