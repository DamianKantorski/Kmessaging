#include "stickers.h"

#include <QLibraryInfo>
#include <QVersionNumber>

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLoggingCategory>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrl>

#include <zlib.h>

Q_LOGGING_CATEGORY(lcStickers, "kmessaging.stickers")

using namespace Qt::StringLiterals;

namespace {
// conversions at once: each is a short ffmpeg run
constexpr int kParallel = 2;
// a .tgs is at most 64 KB packed; its JSON stays well under this
constexpr qint64 kMaxJson = 8 * 1024 * 1024;

QString stickerDir()
{
    static const QString dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + u"/stickers"_s;
    return dir;
}

// gzip (or zlib) to bytes; empty on any error
QByteArray gunzip(const QByteArray &in)
{
    z_stream zs{};
    if (inflateInit2(&zs, 15 + 32) != Z_OK) // 32: gzip or zlib header, either
        return {};
    zs.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(in.constData()));
    zs.avail_in = uInt(in.size());
    QByteArray out;
    char buf[64 * 1024];
    int rc = Z_OK;
    while (rc == Z_OK) {
        zs.next_out = reinterpret_cast<Bytef *>(buf);
        zs.avail_out = sizeof buf;
        rc = inflate(&zs, Z_NO_FLUSH);
        if (rc != Z_OK && rc != Z_STREAM_END)
            break;
        out.append(buf, qsizetype(sizeof buf - zs.avail_out));
        if (out.size() > kMaxJson) {
            rc = Z_DATA_ERROR;
            break;
        }
    }
    inflateEnd(&zs);
    return rc == Z_STREAM_END ? out : QByteArray();
}
}

Stickers::Stickers(QObject *parent)
    : QObject(parent)
{
}

QString Stickers::cached(const QString &path, const QString &ext) const
{
    const QFileInfo fi(path);
    const QByteArray key = (path + u'|' + QString::number(fi.size()) + u'|'
                            + QString::number(fi.lastModified().toMSecsSinceEpoch())).toUtf8();
    return stickerDir() + u'/' + QString::fromLatin1(QCryptographicHash::hash(key, QCryptographicHash::Sha1).toHex()) + ext;
}

QString Stickers::lottieUrl(const QString &path)
{
    if (path.isEmpty() || !QFileInfo::exists(path))
        return {};
    const QString out = cached(path, u".json"_s);
    if (!QFileInfo::exists(out)) {
        QFile in(path);
        if (!in.open(QIODevice::ReadOnly) || in.size() > kMaxJson)
            return {};
        const QByteArray raw = in.readAll();
        // already plain JSON (some packs), or gzipped
        const QByteArray json = raw.startsWith('{') ? raw : gunzip(raw);
        if (json.isEmpty())
            return {};
        QDir().mkpath(stickerDir());
        QSaveFile f(out);
        if (!f.open(QIODevice::WriteOnly) || f.write(json) != json.size() || !f.commit())
            return {};
    }
    return QUrl::fromLocalFile(out).toString();
}

QString Stickers::animatedUrl(const QString &path)
{
    if (path.isEmpty())
        return {};
    // WebM by its EBML header, whatever the file is called
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    if (f.read(4) != QByteArray("\x1A\x45\xDF\xA3", 4))
        return QUrl::fromLocalFile(path).toString();
    f.close();
    const QString out = cached(path, u".webp"_s);
    if (QFileInfo::exists(out))
        return QUrl::fromLocalFile(out).toString();
    if (!m_failed.contains(path) && !m_queue.contains(path) && !m_busy.contains(path)) {
        m_queue.append(path);
        startNext();
    }
    return {};
}

void Stickers::startNext()
{
    const QString ffmpeg = QStandardPaths::findExecutable(u"ffmpeg"_s);
    while (m_running < kParallel && !m_queue.isEmpty()) {
        const QString src = m_queue.takeFirst();
        if (ffmpeg.isEmpty()) {
            m_failed.insert(src);
            continue;
        }
        const QString out = cached(src, u".webp"_s);
        if (QFileInfo::exists(out)) {
            Q_EMIT changed(src);
            continue;
        }
        const QString part = out + u".part.webp"_s;
        m_busy.insert(src);
        QDir().mkpath(stickerDir());
        auto *p = new QProcess(this);
        p->setProcessChannelMode(QProcess::MergedChannels);
        // libvpx's decoder keeps the alpha channel (ffmpeg's own drops it);
        // the WebP is lossy, looped, at most 320 px
        const QStringList common{u"-i"_s, src, u"-an"_s,
                                 u"-vf"_s, u"scale='min(320,iw)':'min(320,ih)':force_original_aspect_ratio=decrease"_s,
                                 u"-c:v"_s, u"libwebp_anim"_s, u"-lossless"_s, u"0"_s, u"-q:v"_s, u"75"_s,
                                 u"-loop"_s, u"0"_s, u"-f"_s, u"webp"_s, part};
        const QStringList head{u"-hide_banner"_s, u"-nostdin"_s, u"-y"_s, u"-v"_s, u"error"_s};
        ++m_running;
        connect(p, &QProcess::finished, this, [this, p, src, out, part, ffmpeg, head, common](int code, QProcess::ExitStatus st) {
            const bool ok = st == QProcess::NormalExit && code == 0 && QFileInfo(part).size() > 0;
            if (!ok && p->property("withVpx").toBool()) {
                // no libvpx in this ffmpeg: once more with its own decoder
                p->setProperty("withVpx", false);
                QFile::remove(part);
                p->start(ffmpeg, head + common);
                return;
            }
            --m_running;
            m_busy.remove(src);
            if (ok && QFile::rename(part, out)) {
                Q_EMIT changed(src);
            } else {
                QFile::remove(part);
                // once more later (the file may have been in the middle of
                // a change), then the still picture for good
                if (m_tries[src]++ < 1) {
                    m_queue.append(src);
                } else {
                    qCWarning(lcStickers) << "could not convert" << src << p->readAll().trimmed().right(300);
                    m_failed.insert(src);
                }
            }
            p->deleteLater();
            startNext();
        });
        p->setProperty("withVpx", true);
        p->start(ffmpeg, head + QStringList{u"-c:v"_s, u"libvpx-vp9"_s} + common);
    }
}

bool Stickers::lottiePlays()
{
    static const bool ok = QLibraryInfo::version() >= QVersionNumber(6, 10);
    return ok;
}
